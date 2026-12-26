// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/kernel/service_registry.hpp>

#include <boost/ut.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {
using namespace boost::ut;

[[nodiscard]] auto
make_provider(std::string service, std::string id, std::string version,
              refrain::kernel::capability_bits capabilities = 0)
    -> refrain::kernel::provider_info {
    return refrain::kernel::provider_info{
        .service = std::move(service),
        .id = std::move(id),
        .version = std::move(version),
        .capabilities = capabilities,
        .instance = nullptr,
        .source = "test",
    };
}

[[nodiscard]] auto error_code_of(const refrain::status &value) -> int {
    return value.has_value() ? -1 : static_cast<int>(value.error().code);
}

/// Sorted instance names as a single string, for readable expectations.
[[nodiscard]] auto
instances_of(const refrain::kernel::service_registry &registry,
             std::string_view service) -> std::string {
    std::string joined;
    for (const auto &instance : registry.active_instances(service)) {
        if (!joined.empty()) {
            joined += ",";
        }
        joined += instance;
    }
    return joined;
}

suite<"kernel/service_registry"> service_registry_tests = [] {
    "registry/add and query a provider"_test = [] {
        refrain::kernel::service_registry registry;
        expect(registry.provider_count() == 0U);
        expect(!registry.has_service("refrain:worldgen"));

        const auto added = registry.add_provider(make_provider(
            "refrain:worldgen", "flat@1", "1.0.0", std::uint64_t{0x1F}));
        expect(added.has_value());
        expect(registry.provider_count() == 1U);
        expect(registry.has_service("refrain:worldgen"));
        expect(!registry.has_service("refrain:render"));

        const auto services = registry.services();
        expect(services.size() == 1U);
        if (services.size() == 1U) {
            expect(services[0] == "refrain:worldgen");
        }

        const auto found = registry.find("refrain:worldgen", "flat@1");
        expect(found.has_value());
        if (found) {
            expect(found->version == "1.0.0");
            expect(found->capabilities == std::uint64_t{0x1F});
        }
        expect(!registry.find("refrain:worldgen", "unknown@1").has_value());
        expect(registry.providers("refrain:worldgen").size() == 1U);
        expect(registry.providers("refrain:render").empty());
        expect(!registry.is_frozen());
        expect(registry.active_count() == 0U);
    };

    "registry/duplicate provider is rejected with already_exists"_test = [] {
        refrain::kernel::service_registry registry;
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "flat@1", "1.0.0"))
                   .has_value());
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "flat@1", "1.0.0"))
                   .has_value() == false);

        const auto duplicate = registry.add_provider(
            make_provider("refrain:worldgen", "flat@1", "1.0.0"));
        expect(error_code_of(duplicate) ==
               static_cast<int>(refrain::error_code::already_exists));
        expect(registry.provider_count() == 1U);

        // Different version or id are distinct candidates.
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "flat@1", "2.0.0"))
                   .has_value());
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "noise@1", "1.0.0"))
                   .has_value());
        expect(registry.provider_count() == 3U);
    };

    "registry/select_active requires a registered provider"_test = [] {
        refrain::kernel::service_registry registry;
        const auto missing =
            registry.select_active("refrain:worldgen", "flat@1");
        expect(error_code_of(missing) ==
               static_cast<int>(refrain::error_code::not_found));

        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "flat@1", "1.0.0"))
                   .has_value());
        expect(
            registry.select_active("refrain:worldgen", "flat@1").has_value());

        const auto active = registry.active_provider("refrain:worldgen");
        expect(active.has_value());
        if (active) {
            expect(active->id == "flat@1");
        }
        expect(!registry.active_provider("refrain:render").has_value());

        const auto active_services = registry.active_services();
        expect(active_services.size() == 1U);
        if (active_services.size() == 1U) {
            expect(active_services[0] == "refrain:worldgen");
        }

        // A provider registered for a different service cannot be activated.
        expect(registry
                   .add_provider(
                       make_provider("refrain:render", "vulkan@1", "1.0.0"))
                   .has_value());
        expect(
            error_code_of(registry.select_active("refrain:render", "flat@1")) ==
            static_cast<int>(refrain::error_code::not_found));
    };

    "registry/selecting a second provider updates the active one"_test = [] {
        refrain::kernel::service_registry registry;
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "flat@1", "1.0.0"))
                   .has_value());
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "noise@1", "1.0.0"))
                   .has_value());

        expect(
            registry.select_active("refrain:worldgen", "flat@1").has_value());
        expect(registry.active_provider("refrain:worldgen")->id == "flat@1");

        expect(
            registry.select_active("refrain:worldgen", "noise@1").has_value());
        const auto active = registry.active_provider("refrain:worldgen");
        expect(active.has_value());
        if (active) {
            expect(active->id == "noise@1");
        }
        expect(registry.active_services().size() == 1U);
        // Re-selection updates the default instance, it does not add one.
        expect(registry.active_count() == 1U);
        expect(instances_of(registry, "refrain:worldgen") == "default");
    };

    "registry/dump is sorted, deterministic and marks the active provider"_test =
        [] {
            refrain::kernel::service_registry registry;
            expect(registry.dump() == "(empty)");

            expect(registry
                       .add_provider(make_provider("refrain:render", "vulkan@1",
                                                   "1.0.0", std::uint64_t{0x3}))
                       .has_value());
            expect(
                registry
                    .add_provider(make_provider("refrain:worldgen", "flat@1",
                                                "1.0.0", std::uint64_t{0x1F}))
                    .has_value());
            expect(registry.select_active("refrain:worldgen", "flat@1")
                       .has_value());

            const std::string dump = registry.dump();
            expect(!dump.empty());
            expect(dump.find("refrain:render -> vulkan@1 [1.0.0] "
                             "caps=0x0000000000000003") != std::string::npos);
            expect(dump.find("refrain:worldgen -> flat@1 [1.0.0] "
                             "caps=0x000000000000001f "
                             "(active: default)") != std::string::npos);
            expect(dump == registry.dump());

            // Providers are ordered by service name: render before worldgen.
            const auto render_position = dump.find("refrain:render");
            const auto worldgen_position = dump.find("refrain:worldgen");
            expect(render_position != std::string::npos);
            expect(worldgen_position != std::string::npos);
            expect(render_position < worldgen_position);
        };

    "registry/clear resets providers and active services"_test = [] {
        refrain::kernel::service_registry registry;
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "flat@1", "1.0.0"))
                   .has_value());
        expect(
            registry.select_active("refrain:worldgen", "flat@1").has_value());
        expect(registry.provider_count() == 1U);

        expect(registry.clear().has_value());

        expect(registry.provider_count() == 0U);
        expect(registry.services().empty());
        expect(registry.active_services().empty());
        expect(registry.active_instances("refrain:worldgen").empty());
        expect(!registry.active_provider("refrain:worldgen").has_value());
        expect(registry.dump() == "(empty)");
        expect(!registry.is_frozen());
    };

    // Multiple versions of the same provider id coexist; the optional version
    // argument selects a specific one and the active provider reports the
    // selected version.
    "registry/select_active honours the version argument"_test = [] {
        refrain::kernel::service_registry registry;
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "flat@1", "1.0.0"))
                   .has_value());
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "flat@1", "2.0.0"))
                   .has_value());

        // Unversioned selection keeps the documented "first registered wins".
        expect(
            registry.select_active("refrain:worldgen", "flat@1").has_value());
        expect(registry.active_provider("refrain:worldgen")->version ==
               "1.0.0");

        expect(registry.select_active("refrain:worldgen", "flat@1", "2.0.0")
                   .has_value());
        const auto active = registry.active_provider("refrain:worldgen");
        expect(active.has_value());
        if (active) {
            expect(active->version == "2.0.0");
        }
        expect(
            registry.find("refrain:worldgen", "flat@1", "2.0.0").has_value());
        expect(
            !registry.find("refrain:worldgen", "flat@1", "3.0.0").has_value());
        // Version 1.0.0 is still a candidate, just not the active one.
        expect(registry.providers("refrain:worldgen").size() == 2U);

        // Selecting an unknown version is not_found, not a silent fallback.
        const auto missing =
            registry.select_active("refrain:worldgen", "flat@1", "9.9.9");
        expect(!missing.has_value());
        if (!missing) {
            expect(missing.error().code == refrain::error_code::not_found);
        }
    };

    // Composition mode "instanced": several providers of one service are active
    // at the same time, each addressed by its instance name.
    "registry/instanced composition coexistence"_test = [] {
        refrain::kernel::service_registry registry;
        expect(registry
                   .add_provider(make_provider("refrain:worldgen", "flat@1",
                                               "1.0.0", std::uint64_t{0x1F}))
                   .has_value());
        expect(registry
                   .add_provider(make_provider("refrain:worldgen", "noise@1",
                                               "1.0.0", std::uint64_t{0x2}))
                   .has_value());

        expect(
            registry.select_active("refrain:worldgen", "flat@1", {}, "primary")
                .has_value());
        expect(
            registry
                .select_active("refrain:worldgen", "noise@1", {}, "secondary")
                .has_value());
        // A provider may be active under several instances at once.
        expect(registry.select_active("refrain:worldgen", "flat@1", {}, "debug")
                   .has_value());

        expect(registry.active_count() == 3U);
        expect(instances_of(registry, "refrain:worldgen") ==
               "debug,primary,secondary");

        const auto primary =
            registry.active_provider("refrain:worldgen", "primary");
        expect(primary.has_value());
        if (primary) {
            expect(primary->id == "flat@1");
        }
        const auto secondary =
            registry.active_provider("refrain:worldgen", "secondary");
        expect(secondary.has_value());
        if (secondary) {
            expect(secondary->id == "noise@1");
        }
        const auto debug =
            registry.active_provider("refrain:worldgen", "debug");
        expect(debug.has_value());
        if (debug) {
            expect(debug->id == "flat@1");
        }

        // The explicit default-instance query sees nothing: no default
        // active.
        expect(!registry.active_provider("refrain:worldgen").has_value());
        expect(!registry.active_provider("refrain:worldgen", "default")
                    .has_value());

        const auto active_services = registry.active_services();
        expect(active_services.size() == 1U);
        if (active_services.size() == 1U) {
            expect(active_services[0] == "refrain:worldgen");
        }
    };

    // "exclusive" composition: the upper resolver activates exactly one
    // provider and addresses the default instance.
    "registry/default instance is the empty instance name"_test = [] {
        refrain::kernel::service_registry registry;
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "flat@1", "1.0.0"))
                   .has_value());
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "noise@1", "1.0.0"))
                   .has_value());

        expect(
            registry.select_active("refrain:worldgen", "flat@1").has_value());
        expect(instances_of(registry, "refrain:worldgen") == "default");
        expect(registry.active_provider("refrain:worldgen", "default")->id ==
               "flat@1");

        // Explicit "default" and the empty instance are the same slot:
        // selecting replaces the active provider instead of adding an instance.
        expect(
            registry.select_active("refrain:worldgen", "noise@1", {}, "default")
                .has_value());
        expect(registry.active_count() == 1U);
        expect(registry.active_provider("refrain:worldgen")->id == "noise@1");
    };

    "registry/unknown instance has no active provider"_test = [] {
        refrain::kernel::service_registry registry;
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "flat@1", "1.0.0"))
                   .has_value());
        expect(
            registry.select_active("refrain:worldgen", "flat@1").has_value());

        expect(
            !registry.active_provider("refrain:worldgen", "typo").has_value());
        expect(!registry.active_provider("refrain:render").has_value());
        expect(registry.active_instances("refrain:worldgen").size() == 1U);
        expect(registry.active_instances("refrain:render").empty());
        expect(registry.active_services().size() == 1U);
    };

    "registry/reselecting an instance updates it in place"_test = [] {
        refrain::kernel::service_registry registry;
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "flat@1", "1.0.0"))
                   .has_value());
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "noise@1", "1.0.0"))
                   .has_value());

        expect(
            registry.select_active("refrain:worldgen", "flat@1", {}, "primary")
                .has_value());
        expect(
            registry.select_active("refrain:worldgen", "noise@1", {}, "primary")
                .has_value());
        expect(registry.active_count() == 1U);
        expect(registry.active_provider("refrain:worldgen", "primary")->id ==
               "noise@1");
    };

    "registry/version selection is per instance"_test = [] {
        refrain::kernel::service_registry registry;
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "flat@1", "1.0.0"))
                   .has_value());
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "flat@1", "2.0.0"))
                   .has_value());

        expect(
            registry.select_active("refrain:worldgen", "flat@1").has_value());
        expect(
            registry
                .select_active("refrain:worldgen", "flat@1", "2.0.0", "primary")
                .has_value());
        expect(registry.active_provider("refrain:worldgen")->version ==
               "1.0.0");
        expect(
            registry.active_provider("refrain:worldgen", "primary")->version ==
            "2.0.0");
        expect(registry.active_count() == 2U);

        // Unknown versions are not_found on any instance.
        expect(error_code_of(registry.select_active(
                   "refrain:worldgen", "flat@1", "9.9.9", "secondary")) ==
               static_cast<int>(refrain::error_code::not_found));
        expect(registry.active_count() == 2U);

        // Updating the default instance to the newer version keeps the primary
        // slot untouched.
        expect(registry.select_active("refrain:worldgen", "flat@1", "2.0.0")
                   .has_value());
        expect(registry.active_provider("refrain:worldgen")->version ==
               "2.0.0");
        expect(
            registry.active_provider("refrain:worldgen", "primary")->version ==
            "2.0.0");
    };

    // Freeze is the post-assembly lifecycle guard for the composition root:
    // mutations fail with `unsupported`, queries (including the copies) keep
    // working, and the frozen state is permanent/idempotent.
    "registry/freeze rejects mutations and keeps queries working"_test = [] {
        refrain::kernel::service_registry registry;
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "flat@1", "1.0.0"))
                   .has_value());
        expect(
            registry.select_active("refrain:worldgen", "flat@1").has_value());
        expect(
            registry.select_active("refrain:worldgen", "flat@1", {}, "primary")
                .has_value());

        registry.freeze();
        expect(registry.is_frozen());
        registry.freeze(); // idempotent
        expect(registry.is_frozen());

        const auto provider_count = registry.provider_count();
        const auto active_count = registry.active_count();
        const std::string dump = registry.dump();

        const auto add = registry.add_provider(
            make_provider("refrain:worldgen", "noise@1", "1.0.0"));
        expect(error_code_of(add) ==
               static_cast<int>(refrain::error_code::unsupported));
        const auto select = registry.select_active("refrain:worldgen", "flat@1",
                                                   {}, "secondary");
        expect(error_code_of(select) ==
               static_cast<int>(refrain::error_code::unsupported));
        const auto clear = registry.clear();
        expect(error_code_of(clear) ==
               static_cast<int>(refrain::error_code::unsupported));

        // Argument validation still reports invalid_argument before the frozen
        // state check.
        expect(error_code_of(registry.select_active("refrain:worldgen", "")) ==
               static_cast<int>(refrain::error_code::invalid_argument));
        expect(error_code_of(registry.add_provider(
                   make_provider("", "orphan@1", "1.0.0"))) ==
               static_cast<int>(refrain::error_code::invalid_argument));

        // Nothing changed and queries still work on the frozen registry.
        expect(registry.provider_count() == provider_count);
        expect(registry.active_count() == active_count);
        expect(registry.dump() == dump);
        expect(registry.active_provider("refrain:worldgen")->id == "flat@1");
        expect(registry.active_provider("refrain:worldgen", "primary")->id ==
               "flat@1");
        expect(registry.find("refrain:worldgen", "flat@1").has_value());
        expect(instances_of(registry, "refrain:worldgen") == "default,primary");
    };

    // Dump stability: candidate order and instance order come from sorted
    // storage, so the text does not depend on registration/selection order.
    "registry/dump lists active instances deterministically"_test = [] {
        refrain::kernel::service_registry first;
        expect(first
                   .add_provider(make_provider("refrain:render", "vulkan@1",
                                               "1.0.0", std::uint64_t{0x3}))
                   .has_value());
        expect(first
                   .add_provider(make_provider("refrain:worldgen", "flat@1",
                                               "1.0.0", std::uint64_t{0x1F}))
                   .has_value());
        expect(first
                   .add_provider(make_provider("refrain:worldgen", "noise@1",
                                               "1.0.0", std::uint64_t{0x2}))
                   .has_value());
        expect(first.select_active("refrain:worldgen", "flat@1", {}, "default")
                   .has_value());
        expect(first.select_active("refrain:worldgen", "noise@1", {}, "primary")
                   .has_value());
        expect(
            first.select_active("refrain:worldgen", "flat@1", {}, "secondary")
                .has_value());

        refrain::kernel::service_registry second;
        expect(second
                   .add_provider(make_provider("refrain:worldgen", "noise@1",
                                               "1.0.0", std::uint64_t{0x2}))
                   .has_value());
        expect(second
                   .add_provider(make_provider("refrain:worldgen", "flat@1",
                                               "1.0.0", std::uint64_t{0x1F}))
                   .has_value());
        expect(second
                   .add_provider(make_provider("refrain:render", "vulkan@1",
                                               "1.0.0", std::uint64_t{0x3}))
                   .has_value());
        expect(
            second.select_active("refrain:worldgen", "flat@1", {}, "secondary")
                .has_value());
        expect(
            second.select_active("refrain:worldgen", "noise@1", {}, "primary")
                .has_value());
        expect(second.select_active("refrain:worldgen", "flat@1", {}, "default")
                   .has_value());

        const std::string dump = first.dump();
        expect(dump == second.dump());
        expect(dump == first.dump());
        expect(dump.find("refrain service registry: 3 provider(s), 3 active "
                         "instance(s)") != std::string::npos);
        expect(dump.find("refrain:render -> vulkan@1 [1.0.0] "
                         "caps=0x0000000000000003\n") != std::string::npos);
        expect(dump.find("refrain:worldgen -> flat@1 [1.0.0] "
                         "caps=0x000000000000001f (active: default, "
                         "secondary)\n") != std::string::npos);
        expect(dump.find("refrain:worldgen -> noise@1 [1.0.0] "
                         "caps=0x0000000000000002 (active: primary)\n") !=
               std::string::npos);
    };

    // Queries return self-contained copies rather than raw pointers into a
    // std::vector that a concurrent add_provider()/clear() could reallocate
    // (UAF). Hammering the registry from several threads must stay consistent
    // (run under TSan to verify the absence of data races). The instanced write
    // path (per-instance select_active) is
    // exercised concurrently with the same queries.
    "registry/concurrent add and query never dangle"_test = [] {
        refrain::kernel::service_registry registry;
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "flat@1", "1.0.0"))
                   .has_value());
        expect(
            registry.select_active("refrain:worldgen", "flat@1").has_value());

        constexpr int writer_count{3};
        constexpr int per_writer{100};
        std::atomic<int> mismatches{0};
        std::vector<std::thread> writers{};
        writers.reserve(writer_count);
        for (int writer = 0; writer < writer_count; ++writer) {
            writers.emplace_back([&registry, &mismatches, writer] {
                const std::string instance{"writer-" + std::to_string(writer)};
                for (int index = 0; index < per_writer; ++index) {
                    const std::string id{"extra-" + std::to_string(writer) +
                                         "-" + std::to_string(index)};
                    (void)registry.add_provider(
                        make_provider("refrain:render", id, "1.0.0"));
                }
                // Activate this writer's own instance, then query it: only this
                // thread ever writes that slot, so its value must be stable.
                const std::string id{"extra-" + std::to_string(writer) + "-" +
                                     std::to_string(per_writer - 1)};
                if (!registry.select_active("refrain:render", id, {}, instance)
                         .has_value()) {
                    mismatches.fetch_add(1, std::memory_order_relaxed);
                }
                for (int query = 0; query < 25; ++query) {
                    const auto selected =
                        registry.active_provider("refrain:render", instance);
                    if (!selected || selected->id != id) {
                        mismatches.fetch_add(1, std::memory_order_relaxed);
                    }
                }
            });
        }

        for (int query = 0; query < 500; ++query) {
            const auto active = registry.active_provider("refrain:worldgen");
            if (!active || active->id != "flat@1") {
                mismatches.fetch_add(1, std::memory_order_relaxed);
            }
            const auto found = registry.find("refrain:worldgen", "flat@1");
            if (!found || found->version != "1.0.0") {
                mismatches.fetch_add(1, std::memory_order_relaxed);
            }
            (void)registry.active_instances("refrain:worldgen");
            (void)registry.active_instances("refrain:render");
            (void)registry.active_count();
            (void)registry.has_service("refrain:render");
            (void)registry.provider_count();
        }

        for (auto &writer : writers) {
            writer.join();
        }
        expect(mismatches.load(std::memory_order_relaxed) == 0);
        expect(registry.provider_count() ==
               static_cast<std::size_t>(1 + writer_count * per_writer));
        expect(registry.active_provider("refrain:worldgen")->id == "flat@1");
        expect(registry.active_instances("refrain:render").size() ==
               static_cast<std::size_t>(writer_count));
    };

    // -----------------------------------------------------------------------
    // hot composition epochs
    // -----------------------------------------------------------------------

    // `select_active()` publishes the new payload and its generation in one
    // step: a handle cached from the previous composition can neither validate
    // nor acquire once the switch is visible, even before `commit_epoch()`.
    "registry/select_active stales a cached handle immediately"_test = [] {
        refrain::kernel::service_registry registry;
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "flat@1", "1.0.0"))
                   .has_value());
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "noise@1", "1.0.0"))
                   .has_value());
        expect(
            registry.select_active("refrain:worldgen", "flat@1").has_value());
        expect(registry.commit_epoch().has_value());

        const auto before{registry.query("refrain:worldgen")};
        expect(before.has_value());
        if (!before) {
            return;
        }
        expect(before->provider.id == "flat@1");
        expect(registry.validate(*before).has_value());

        // Switch the slot without a commit in between: the new provider is
        // already visible, so the cached handle must be stale now.
        expect(
            registry.select_active("refrain:worldgen", "noise@1").has_value());
        expect(registry.active_provider("refrain:worldgen")->id == "noise@1");

        const auto stale{registry.validate(*before)};
        expect(!stale.has_value());
        if (!stale) {
            expect(stale.error().code == refrain::error_code::stale);
        }
        const auto stale_lease{registry.acquire(*before)};
        expect(!stale_lease.has_value());
        if (!stale_lease) {
            expect(stale_lease.error().code == refrain::error_code::stale);
        }

        // A handle taken after the switch is current and stays valid across
        // the commit that publishes the epoch: the commit does not stamp a
        // second generation for a payload it did not change.
        const auto after{registry.query("refrain:worldgen")};
        expect(after.has_value());
        if (!after) {
            return;
        }
        expect(after->provider.id == "noise@1");
        expect(after->generation != before->generation);
        expect(registry.validate(*after).has_value());
        expect(registry.acquire(*after).has_value());

        const auto epoch_before{registry.epoch()};
        expect(registry.commit_epoch().has_value());
        expect(registry.epoch() == epoch_before + 1);
        expect(registry.generation("refrain:worldgen") == after->generation);
        expect(registry.validate(*after).has_value());
    };

    "registry/commit publishes generations and advances the epoch"_test = [] {
        refrain::kernel::service_registry registry;
        expect(registry.epoch() == 0U);
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "flat@1", "1.0.0"))
                   .has_value());
        expect(
            registry.select_active("refrain:worldgen", "flat@1").has_value());
        // Nothing is generation-stamped before the first commit.
        expect(registry.commit_epoch().has_value());
        expect(registry.epoch() == 1U);
        expect(registry.generation("refrain:worldgen") == 1U);

        const auto first = registry.query("refrain:worldgen");
        expect(first.has_value());
        if (!first) {
            return;
        }
        expect(first->generation == 1U);
        expect(first->epoch == 1U);
        expect(registry.validate(*first).has_value());

        // A staged replacement is invisible until the commit.
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "noise@1", "1.0.0"))
                   .has_value());
        expect(
            registry.stage_active("refrain:worldgen", "noise@1").has_value());
        expect(registry.has_staged());
        const auto before = registry.active_provider("refrain:worldgen");
        expect(before.has_value() && before->id == "flat@1");
        expect(registry.epoch() == 1U);

        expect(registry.commit_epoch().has_value());
        expect(registry.epoch() == 2U);
        expect(registry.generation("refrain:worldgen") == 2U);
        expect(registry.active_provider("refrain:worldgen")->id == "noise@1");
        expect(!registry.has_staged());

        // The handle from the previous generation fails closed.
        const auto stale = registry.validate(*first);
        expect(!stale.has_value());
        if (!stale) {
            expect(stale.error().code == refrain::error_code::stale);
        }
        const auto resigned = registry.query("refrain:worldgen");
        expect(resigned.has_value());
        if (resigned) {
            expect(resigned->generation == 2U);
            expect(resigned->provider.id == "noise@1");
            expect(registry.validate(*resigned).has_value());
        }
    };

    "registry/staged retirement makes the slot unavailable and the handle "
    "stale"_test = [] {
        refrain::kernel::service_registry registry;
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "flat@1", "1.0.0"))
                   .has_value());
        expect(
            registry.select_active("refrain:worldgen", "flat@1").has_value());
        expect(registry.commit_epoch().has_value());
        const auto handle = registry.query("refrain:worldgen");
        expect(handle.has_value());

        expect(registry.stage_retire("refrain:worldgen").has_value());
        expect(registry.active_provider("refrain:worldgen").has_value());
        expect(registry.commit_epoch().has_value());
        expect(!registry.active_provider("refrain:worldgen").has_value());
        expect(registry.active_instances("refrain:worldgen").empty());
        const auto missing = registry.query("refrain:worldgen");
        expect(!missing.has_value());
        if (!missing) {
            expect(missing.error().code == refrain::error_code::not_found);
        }
        if (handle) {
            const auto stale = registry.validate(*handle);
            expect(!stale.has_value());
            if (!stale) {
                expect(stale.error().code == refrain::error_code::stale);
            }
        }

        // Reactivating never reuses the retired generation number.
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "flat@2", "1.0.0"))
                   .has_value());
        expect(
            registry.select_active("refrain:worldgen", "flat@2").has_value());
        expect(registry.commit_epoch().has_value());
        expect(registry.generation("refrain:worldgen") == 3U);
        const auto current = registry.query("refrain:worldgen");
        expect(current.has_value());
        if (current) {
            expect(registry.validate(*current).has_value());
        }
    };

    "registry/abort_staging leaves the committed epoch untouched"_test = [] {
        refrain::kernel::service_registry registry;
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "flat@1", "1.0.0"))
                   .has_value());
        expect(
            registry.select_active("refrain:worldgen", "flat@1").has_value());
        expect(registry.commit_epoch().has_value());
        const auto epoch_before = registry.epoch();

        auto serial = registry.add_staged_provider(
            make_provider("refrain:worldgen", "noise@1", "1.0.0"));
        expect(serial.has_value());
        if (!serial) {
            return;
        }
        expect(registry.stage_active(*serial, "refrain:worldgen").has_value());
        expect(registry.has_staged());
        registry.abort_staging();
        expect(!registry.has_staged());
        expect(registry.epoch() == epoch_before);
        expect(registry.active_provider("refrain:worldgen")->id == "flat@1");
        expect(registry.remove_provider(*serial).has_value());
    };

    "registry/retiring an active candidate needs the slot retired first"_test =
        [] {
            refrain::kernel::service_registry registry;
            auto serial = registry.add_provider_serial(
                make_provider("refrain:worldgen", "flat@1", "1.0.0"));
            expect(serial.has_value());
            if (!serial) {
                return;
            }
            expect(registry.select_active("refrain:worldgen", "flat@1")
                       .has_value());
            const auto active_removal = registry.remove_provider(*serial);
            expect(!active_removal.has_value());
            if (!active_removal) {
                expect(active_removal.error().code ==
                       refrain::error_code::already_exists);
            }
            expect(registry.stage_retire("refrain:worldgen").has_value());
            expect(registry.commit_epoch().has_value());
            expect(registry.remove_provider(*serial).has_value());
        };

    "registry/sealed services stay immutable"_test = [] {
        refrain::kernel::service_registry registry;
        expect(registry
                   .add_provider(
                       make_provider("refrain:host.core", "host", "1.0.0"))
                   .has_value());
        expect(registry.select_active("refrain:host.core", "host").has_value());
        expect(registry.seal("refrain:host.core").has_value());
        expect(registry.is_sealed("refrain:host.core"));

        expect(!registry
                    .add_provider(
                        make_provider("refrain:host.core", "other", "1.0.0"))
                    .has_value());
        expect(!registry.stage_retire("refrain:host.core").has_value());
        auto serial = registry.add_staged_provider(
            make_provider("refrain:host.core", "other", "1.0.0"));
        expect(!serial.has_value());
        expect(
            registry.select_active("refrain:host.core", "other").has_value() ==
            false);
        // The committed provider is still queryable.
        expect(registry.active_provider("refrain:host.core")->id == "host");
    };

    "registry/quiesce rejects new leases and drains in-flight calls"_test = [] {
        refrain::kernel::service_registry registry;
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "flat@1", "1.0.0"))
                   .has_value());
        expect(
            registry.select_active("refrain:worldgen", "flat@1").has_value());
        expect(registry.commit_epoch().has_value());
        const auto handle = registry.query("refrain:worldgen");
        expect(handle.has_value());
        if (!handle) {
            return;
        }

        auto lease = registry.acquire(*handle);
        expect(lease.has_value());
        expect(registry.in_flight("refrain:worldgen") == 1U);
        expect(registry.quiesce("refrain:worldgen").has_value());
        // New calls are refused while the old one is still inside.
        const auto late = registry.acquire("refrain:worldgen");
        expect(!late.has_value());
        if (!late) {
            expect(late.error().code == refrain::error_code::stale);
        }
        expect(registry.query("refrain:worldgen").has_value() == false);
        const auto timeout =
            registry.drain("refrain:worldgen", std::chrono::milliseconds{10});
        expect(!timeout.has_value());
        if (!timeout) {
            expect(timeout.error().code == refrain::error_code::timeout);
        }
        lease->release();
        expect(
            registry.drain("refrain:worldgen", std::chrono::milliseconds{100})
                .has_value());
        expect(registry.in_flight("refrain:worldgen") == 0U);
        expect(registry.resume("refrain:worldgen").has_value());
        expect(registry.query("refrain:worldgen").has_value());
        registry.abort_staging();
    };

    "registry/snapshot reports one committed epoch with sorted slots"_test =
        [] {
            refrain::kernel::service_registry registry;
            expect(registry
                       .add_provider(make_provider("refrain:permissions",
                                                   "base@1", "1.0.0", 1))
                       .has_value());
            expect(registry
                       .add_provider(make_provider("refrain:permissions",
                                                   "inner@1", "1.0.0", 2))
                       .has_value());
            expect(registry
                       .add_provider(make_provider("refrain:permissions",
                                                   "outer@1", "1.0.0", 3))
                       .has_value());
            expect(registry.select_active("refrain:permissions", "base@1")
                       .has_value());
            expect(registry
                       .select_active("refrain:permissions", "inner@1", {},
                                      "chain:0")
                       .has_value());
            expect(registry
                       .select_active("refrain:permissions", "outer@1", {},
                                      "chain:1")
                       .has_value());
            expect(registry.commit_epoch().has_value());

            const auto all{registry.snapshot("refrain:permissions")};
            expect(all.epoch == 1U);
            expect(all.slots.size() == 3U);
            if (all.slots.size() == 3U) {
                // Ascending instance-name order, base included.
                expect(all.slots[0].instance == "chain:0");
                expect(all.slots[1].instance == "chain:1");
                expect(all.slots[2].instance ==
                       refrain::kernel::service_registry::default_instance);
                expect(all.slots[0].generation == 1U);
                expect(all.slots[0].epoch == 1U);
            }
            const auto wrappers{
                registry.snapshot("refrain:permissions", "chain:")};
            expect(wrappers.epoch == 1U);
            expect(wrappers.slots.size() == 2U);
            if (wrappers.slots.size() == 2U) {
                expect(wrappers.slots[0].provider.capabilities == 2U);
                expect(wrappers.slots[1].provider.capabilities == 3U);
            }
            expect(registry.snapshot("refrain:missing").slots.empty());
        };

    "registry/snapshot publishes every slot with its epoch"_test = [] {
        refrain::kernel::service_registry registry;
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "flat@1", "1.0.0"))
                   .has_value());
        const auto next{registry.add_staged_provider(
            make_provider("refrain:worldgen", "flat@1", "1.0.0", 0x2))};
        expect(next.has_value());
        if (!next) {
            return;
        }
        expect(
            registry.select_active("refrain:worldgen", "flat@1").has_value());
        expect(registry.stage_active(*next, "refrain:worldgen", "chain:0")
                   .has_value());
        expect(registry.commit_epoch().has_value());

        // The epoch and the slot payload are published in one critical
        // section, so a snapshot can never report the new epoch with the old
        // payload or the reverse.
        const auto snapshot{registry.snapshot("refrain:worldgen")};
        expect(snapshot.epoch == 1U);
        expect(snapshot.slots.size() == 2U);
        for (const auto &slot : snapshot.slots) {
            expect(slot.epoch == snapshot.epoch);
        }
        const auto chained{registry.snapshot("refrain:worldgen", "chain:")};
        expect(chained.slots.size() == 1U);
        if (chained.slots.size() == 1U) {
            expect(chained.slots[0].provider.capabilities == 0x2U);
        }
    };

    "registry/a retired candidate is not re-resolved by first-registered "
    "order"_test = [] {
        refrain::kernel::service_registry registry;
        // Two generations of one wrapper share the service/id/version text; the
        // committed slot points at the newer serial while `find()` keeps
        // reporting the first registered candidate.
        const auto old_serial{registry.add_provider_serial(
            make_provider("refrain:permissions", "wrapper@1", "1.0.0", 1))};
        const auto new_serial{registry.add_staged_provider(
            make_provider("refrain:permissions", "wrapper@1", "1.0.0", 2))};
        expect(old_serial.has_value());
        expect(new_serial.has_value());
        if (!old_serial || !new_serial) {
            return;
        }
        expect(
            registry.stage_active(*new_serial, "refrain:permissions", "chain:0")
                .has_value());
        expect(registry.commit_epoch().has_value());

        const auto stale{registry.find("refrain:permissions", "wrapper@1")};
        expect(stale.has_value());
        if (stale) {
            expect(stale->capabilities == 1U);
        }
        const auto snapshot{registry.snapshot("refrain:permissions", "chain:")};
        expect(snapshot.slots.size() == 1U);
        if (snapshot.slots.size() != 1U) {
            return;
        }
        expect(snapshot.slots[0].provider.capabilities == 2U);
        // A resolver that reads the committed slot can lease exactly the table
        // it resolved, and the retired predecessor stays unleased.
        expect(registry.acquire(snapshot.slots[0]).has_value());

        // Dropping the retired candidate cannot change the committed slot.
        expect(registry.remove_provider(*old_serial).has_value());
        const auto after{registry.snapshot("refrain:permissions", "chain:")};
        expect(after.slots.size() == 1U);
        if (after.slots.size() == 1U) {
            expect(after.slots[0].provider.capabilities == 2U);
            expect(registry.acquire(after.slots[0]).has_value());
        }
    };

    "registry/snapshot still reports a quiescing slot and refuses its lease"_test =
        [] {
            refrain::kernel::service_registry registry;
            expect(registry
                       .add_provider(make_provider("refrain:permissions",
                                                   "wrapper@1", "1.0.0"))
                       .has_value());
            expect(registry
                       .select_active("refrain:permissions", "wrapper@1", {},
                                      "chain:0")
                       .has_value());
            expect(registry.commit_epoch().has_value());
            const auto handle =
                registry.query("refrain:permissions", "chain:0");
            expect(handle.has_value());
            if (!handle) {
                return;
            }
            expect(
                registry.quiesce("refrain:permissions", "chain:0").has_value());
            // The snapshot reports the slot the committed generation still
            // owns; the lease is what rejects a call during the switch.
            const auto snapshot{
                registry.snapshot("refrain:permissions", "chain:")};
            expect(snapshot.slots.size() == 1U);
            const auto lease{registry.acquire(snapshot.slots[0])};
            expect(!lease.has_value());
            if (!lease) {
                expect(lease.error().code == refrain::error_code::stale);
            }
            expect(
                registry.resume("refrain:permissions", "chain:0").has_value());
            expect(registry.acquire(snapshot.slots[0]).has_value());
        };

    "registry/replace_active_provider leaves the previous provider intact on "
    "a duplicate failure"_test = [] {
        refrain::kernel::service_registry registry;
        const auto old_serial{registry.add_provider_serial(
            make_provider("refrain:permissions", "wrapper@1", "1.0.0", 1))};
        expect(old_serial.has_value());
        if (!old_serial) {
            return;
        }
        expect(registry
                   .select_active("refrain:permissions", "wrapper@1", {},
                                  "chain:0")
                   .has_value());
        expect(registry.commit_epoch().has_value());
        // A second candidate with the same service/id/version blocks the
        // replacement, but the running provider must remain selected.
        expect(registry
                   .add_staged_provider(make_provider("refrain:permissions",
                                                      "wrapper@1", "1.0.0", 4))
                   .has_value());
        const auto old_handle{registry.query("refrain:permissions", "chain:0")};
        expect(old_handle.has_value());
        if (!old_handle) {
            return;
        }
        const auto rejected{registry.replace_active_provider(
            *old_serial,
            make_provider("refrain:permissions", "wrapper@1", "1.0.0", 9),
            "chain:0")};
        expect(!rejected.has_value());
        if (!rejected) {
            expect(rejected.error().code ==
                   refrain::error_code::already_exists);
        }
        expect(registry.validate(*old_handle).has_value());
        const auto current{registry.query("refrain:permissions", "chain:0")};
        expect(current.has_value());
        if (current) {
            expect(current->provider.capabilities == 1U);
            expect(current->generation == 1U);
        }
        expect(registry.provider_count() == 2U);
        expect(registry.active_count() == 1U);
        expect(registry.epoch() == 1U);
    };

    "registry/withdraw and replace_active_provider keep the committed epoch"_test =
        [] {
            refrain::kernel::service_registry registry;
            const auto old_serial{registry.add_provider_serial(
                make_provider("refrain:permissions", "wrapper@1", "1.0.0", 1))};
            expect(old_serial.has_value());
            if (!old_serial) {
                return;
            }
            expect(registry
                       .select_active("refrain:permissions", "wrapper@1", {},
                                      "chain:0")
                       .has_value());
            expect(registry.commit_epoch().has_value());
            expect(registry.epoch() == 1U);
            const auto old_handle{
                registry.query("refrain:permissions", "chain:0")};
            expect(old_handle.has_value());
            if (!old_handle) {
                return;
            }
            expect(old_handle->generation == 1U);

            const auto replaced{registry.replace_active_provider(
                *old_serial,
                make_provider("refrain:permissions", "wrapper@1", "1.0.0", 9),
                "chain:0")};
            expect(replaced.has_value());
            if (!replaced) {
                return;
            }
            expect(registry.epoch() == 1U);
            expect(registry.validate(*old_handle).error().code ==
                   refrain::error_code::stale);
            const auto current{
                registry.query("refrain:permissions", "chain:0")};
            expect(current.has_value());
            if (current) {
                expect(current->generation == 2U);
                expect(current->provider.capabilities == 9U);
                expect(current->epoch == 1U);
            }
            // The replacement does not leave a dirty first-publish marker for
            // the next commit to account for.
            expect(registry.commit_epoch().has_value());
            expect(registry.epoch() == 1U);

            expect(registry.withdraw_provider(*replaced).has_value());
            expect(registry.epoch() == 1U);
            expect(registry.provider_count() == 0U);
            expect(registry.active_count() == 0U);
            expect(
                !registry.query("refrain:permissions", "chain:0").has_value());
            expect(registry.validate(*old_handle).error().code ==
                   refrain::error_code::stale);
            expect(registry.commit_epoch().has_value());
            expect(registry.epoch() == 1U);
        };

    "registry/dump reports the committed epoch"_test = [] {
        refrain::kernel::service_registry registry;
        expect(registry
                   .add_provider(
                       make_provider("refrain:worldgen", "flat@1", "1.0.0"))
                   .has_value());
        expect(
            registry.select_active("refrain:worldgen", "flat@1").has_value());
        expect(registry.commit_epoch().has_value());
        expect(registry.dump().find("epoch 1") != std::string::npos);
    };
};

} // namespace
