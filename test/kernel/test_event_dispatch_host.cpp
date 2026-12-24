// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// Host kernel event bridge: generated mode metadata validates the C ABI
// subscribe/publish calls and a mismatched mode is rejected before any
// callback runs.

#include <refrain/app/host_context.hpp>
#include <refrain/contracts/services/hooks.hpp>
#include <refrain/contracts/services/hooks_abi.h>
#include <refrain/host/kernel_api.hpp>
#include <refrain/mod/host.hpp>

#include <boost/ut.hpp>

#include <atomic>
#include <cstdint>
#include <string>

namespace {

using namespace boost::ut;

namespace host = refrain::host;
namespace app = refrain::app;
namespace mod = refrain::mod;
namespace hooks = refrain::services::hooks;

struct event_sink {
    std::atomic<int> calls{0};
    std::string last{};
};

void on_permission(void *userdata, void *payload, std::uint64_t size) {
    auto *sink{static_cast<event_sink *>(userdata)};
    if (size != REFRAIN_SERVICES_HOOKS_EVENT_PERMISSION_CHECK_SIZE) {
        return;
    }
    const auto *event{
        static_cast<const refrain_services_hooks_permission_check *>(payload)};
    ++sink->calls;
    sink->last.assign(reinterpret_cast<const char *>(event->node.data),
                      static_cast<std::size_t>(event->node.len));
}

void on_packet(void *userdata, void *payload, std::uint64_t size) {
    auto *sink{static_cast<event_sink *>(userdata)};
    ++sink->calls;
    static_cast<void>(payload);
    static_cast<void>(size);
}

const suite event_dispatch_host_tests = [] {
    "host/kernel mode-aware events validate the declared mode"_test = [] {
        mod::host owner{};
        app::host_context context{owner};
        const auto api{host::make_kernel_provider(context)};

        event_sink sink{};
        const auto check_type{
            REFRAIN_SERVICES_HOOKS_EVENT_PERMISSION_CHECK_TYPE};
        const auto subscribe_ok{api.event_subscribe_mode(
            check_type, REFRAIN_EVENT_DISPATCH_DECIDE, &on_permission, &sink)};
        expect(subscribe_ok.has_value());
        if (!subscribe_ok) {
            return;
        }

        // A mode that differs from the contract declaration is rejected.
        const auto wrong_subscribe{api.event_subscribe_mode(
            check_type, REFRAIN_EVENT_DISPATCH_EMIT, &on_permission, &sink)};
        expect(!wrong_subscribe.has_value());
        expect(wrong_subscribe.error() ==
               host::kernel::kernel_error::invalid_argument);

        // An event type outside the generated catalog is rejected.
        const auto unknown_subscribe{api.event_subscribe_mode(
            1234, REFRAIN_EVENT_DISPATCH_DECIDE, &on_permission, &sink)};
        expect(!unknown_subscribe.has_value());
        expect(unknown_subscribe.error() ==
               host::kernel::kernel_error::not_found);

        refrain_services_hooks_permission_check payload{};
        payload.source_key = 7;
        payload.player = 1;
        payload.node =
            refrain_str{reinterpret_cast<const std::uint8_t *>("refrain.test"),
                        sizeof("refrain.test") - 1};

        // A mismatched publish mode is rejected without invoking callbacks.
        const auto wrong_publish{
            api.event_publish_mode(check_type, REFRAIN_EVENT_DISPATCH_EMIT,
                                   &payload, sizeof(payload))};
        expect(!wrong_publish.has_value());
        expect(wrong_publish.error() ==
               host::kernel::kernel_error::invalid_argument);
        expect(sink.calls.load() == 0);

        const auto publish_ok{
            api.event_publish_mode(check_type, REFRAIN_EVENT_DISPATCH_DECIDE,
                                   &payload, sizeof(payload))};
        expect(publish_ok.has_value());
        expect(sink.calls.load() == 1);
        expect(sink.last == "refrain.test");

        const auto unknown_publish{api.event_publish_mode(
            9999, REFRAIN_EVENT_DISPATCH_DECIDE, &payload, sizeof(payload))};
        expect(!unknown_publish.has_value());
        expect(unknown_publish.error() ==
               host::kernel::kernel_error::not_found);
        expect(sink.calls.load() == 1);

        expect(api.event_unsubscribe(*subscribe_ok).has_value());

        // Legacy mode-less subscriptions keep working for event types outside
        // the catalog (raw application-defined ids).
        event_sink legacy{};
        const auto legacy_sub{api.event_subscribe(42, &on_packet, &legacy)};
        expect(legacy_sub.has_value());
        if (legacy_sub) {
            api.event_publish(42, &payload, sizeof(payload));
            expect(legacy.calls.load() == 1);
            expect(api.event_unsubscribe(*legacy_sub).has_value());
        }
        // A declared event is accepted through the legacy form as well.
        const auto packet_type{REFRAIN_SERVICES_HOOKS_EVENT_PACKET_FILTER_TYPE};
        const auto packet_sub{api.event_subscribe_mode(
            packet_type, REFRAIN_EVENT_DISPATCH_DECIDE, &on_packet, &legacy)};
        expect(packet_sub.has_value());
        if (packet_sub) {
            const auto packet_mode{api.event_publish_mode(
                packet_type, REFRAIN_EVENT_DISPATCH_DECIDE, &payload,
                sizeof(payload))};
            expect(packet_mode.has_value());
            expect(api.event_unsubscribe(*packet_sub).has_value());
        }
    };
};

} // namespace
