// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// Compile-time checks over the generated dispatch metadata: each event's
// declared mode is visible in its trait, C macro and catalog entry, and only
// the matching typed dispatch function participates in overload resolution.

#include <refrain/contracts/services/hooks.hpp>
#include <refrain/contracts/services/sim.hpp>
#include <refrain/metadata.hpp>

#include <boost/ut.hpp>

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace boost::ut;

namespace hooks = refrain::services::hooks;
namespace sim = refrain::services::sim;
namespace events = refrain::core::events;
namespace contracts = refrain::contracts;
namespace metadata = refrain::metadata;

static_assert(contracts::event_traits<hooks::permission_check>::is_event);
static_assert(contracts::event_traits<hooks::permission_check>::dispatch ==
              contracts::event_dispatch_mode::decide);
static_assert(contracts::event_traits<hooks::packet_filter>::dispatch ==
              contracts::event_dispatch_mode::decide);
static_assert(contracts::event_traits<hooks::command_intercept>::dispatch ==
              contracts::event_dispatch_mode::around);
static_assert(contracts::event_traits<hooks::movement_transform>::dispatch ==
              contracts::event_dispatch_mode::pipeline);
static_assert(contracts::event_traits<hooks::teleport_transform>::dispatch ==
              contracts::event_dispatch_mode::pipeline);
static_assert(contracts::event_traits<sim::tick_event>::dispatch ==
              contracts::event_dispatch_mode::emit);
static_assert(contracts::event_traits<hooks::permission_check>::dispatch_code ==
              1U);
static_assert(
    contracts::event_traits<hooks::command_intercept>::dispatch_code == 2U);
static_assert(
    contracts::event_traits<hooks::movement_transform>::dispatch_code == 3U);
static_assert(contracts::event_traits<hooks::permission_check>::dispatch_name ==
              "decide");

static_assert(REFRAIN_SERVICES_HOOKS_EVENT_PERMISSION_CHECK_DISPATCH ==
              REFRAIN_EVENT_DISPATCH_DECIDE);
static_assert(REFRAIN_SERVICES_HOOKS_EVENT_COMMAND_INTERCEPT_DISPATCH ==
              REFRAIN_EVENT_DISPATCH_AROUND);
static_assert(REFRAIN_SERVICES_HOOKS_EVENT_MOVEMENT_TRANSFORM_DISPATCH ==
              REFRAIN_EVENT_DISPATCH_PIPELINE);
static_assert(REFRAIN_SERVICES_SIM_EVENT_TICK_EVENT_DISPATCH ==
              REFRAIN_EVENT_DISPATCH_EMIT);

// The declared mode selects exactly one typed dispatch function per event.
template <typename Event>
concept can_hooks_emit = requires(const Event &event, events::typed_bus &bus) {
    hooks::event_dispatch::emit(event, bus);
};
template <typename Event>
concept can_hooks_decide =
    requires(const Event &event, events::typed_bus &bus) {
        hooks::event_dispatch::decide(event, bus);
    };
template <typename Event>
concept can_hooks_around = requires(Event &event, events::typed_bus &bus) {
    hooks::event_dispatch::around(event, bus);
};
template <typename Event>
concept can_hooks_pipeline =
    requires(const Event &event, events::typed_bus &bus) {
        hooks::event_dispatch::pipeline(event, bus);
    };
template <typename Event>
concept can_hooks_parallel =
    requires(const Event &event, events::typed_bus &bus) {
        hooks::event_dispatch::parallel(event, bus);
    };
template <typename Event>
concept can_sim_emit = requires(const Event &event, events::typed_bus &bus) {
    sim::event_dispatch::emit(event, bus);
};

static_assert(can_hooks_decide<hooks::permission_check>);
static_assert(!can_hooks_emit<hooks::permission_check>);
static_assert(!can_hooks_around<hooks::permission_check>);
static_assert(!can_hooks_pipeline<hooks::permission_check>);
static_assert(!can_hooks_parallel<hooks::permission_check>);
static_assert(can_hooks_decide<hooks::packet_filter>);
static_assert(can_hooks_around<hooks::command_intercept>);
static_assert(!can_hooks_pipeline<hooks::command_intercept>);
static_assert(can_hooks_pipeline<hooks::movement_transform>);
static_assert(!can_hooks_emit<hooks::movement_transform>);
static_assert(can_sim_emit<sim::tick_event>);
static_assert(!can_sim_emit<hooks::permission_check>);

const suite generated_event_dispatch_tests = [] {
    "schema/generated event catalog exposes every declared dispatch mode"_test =
        [] {
            const auto *check{
                metadata::event_by_type(hooks::permission_check_type)};
            expect(check != nullptr);
            if (check != nullptr) {
                expect(check->dispatch ==
                       static_cast<std::uint32_t>(
                           contracts::event_dispatch_mode::decide));
                expect(check->dispatch_name == "decide");
                expect(check->module == "refrain::services::hooks");
                expect(check->payload_size == sizeof(hooks::permission_check));
            }
            const auto *intercept{
                metadata::event_by_type(hooks::command_intercept_type)};
            expect(intercept != nullptr);
            if (intercept != nullptr) {
                expect(intercept->dispatch_name == "around");
            }
            const auto *movement{
                metadata::event_by_type(hooks::movement_transform_type)};
            expect(movement != nullptr);
            if (movement != nullptr) {
                expect(movement->dispatch_name == "pipeline");
            }
            const auto *tick{metadata::event_by_type(sim::tick_event_type)};
            expect(tick != nullptr);
            if (tick != nullptr) {
                expect(tick->dispatch_name == "emit");
                expect(tick->batch == false);
                expect(tick->cancellable == false);
            }
            const auto *by_id{metadata::event_by_id(
                "refrain:event/refrain/services/hooks/permission_check")};
            expect(by_id == check);
            expect(metadata::event_by_type(0xFFFFFFFFULL) == nullptr);
            expect(metadata::event_by_id("refrain:event/missing") == nullptr);
        };

    "schema/event catalog file matches the generated metadata table"_test = [] {
        const std::filesystem::path catalog_path{
            std::filesystem::path{REFRAIN_SOURCE_DIR} /
            "sdk/generated/event_catalog.txt"};
        std::ifstream input{catalog_path};
        expect(static_cast<bool>(input));
        if (!input) {
            return;
        }
        std::size_t lines{0};
        std::string line{};
        while (std::getline(input, line)) {
            if (line.empty() || line.front() == '#') {
                continue;
            }
            ++lines;
            std::vector<std::string_view> fields{};
            std::string_view view{line};
            std::size_t start{0};
            while (start <= view.size()) {
                const auto end{view.find('|', start)};
                if (end == std::string_view::npos) {
                    fields.push_back(view.substr(start));
                    break;
                }
                fields.push_back(view.substr(start, end - start));
                start = end + 1;
            }
            expect(fields.size() == 8U);
            if (fields.size() != 8U) {
                continue;
            }
            const auto *entry{metadata::event_by_id(fields[0])};
            expect(entry != nullptr);
            if (entry == nullptr) {
                continue;
            }
            expect(entry->module == fields[1]);
            expect(entry->type ==
                   std::stoull(std::string{fields[2]}, nullptr, 16));
            expect(entry->dispatch_name == fields[3]);
            expect(entry->module_version == fields[4]);
            expect(entry->batch == (fields[5] == "1"));
            expect(entry->cancellable == (fields[6] == "1"));
            expect(entry->payload_size == static_cast<std::uint32_t>(std::stoul(
                                              std::string{fields[7]})));
            expect(entry->dispatch ==
                   static_cast<std::uint32_t>(
                       contracts::parse_event_dispatch_mode(fields[3]).value_or(
                           contracts::event_dispatch_mode::emit)));
        }
        expect(lines == metadata::events.size());
    };
};

} // namespace
