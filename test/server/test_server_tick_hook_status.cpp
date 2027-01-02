// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// Server tick-hook dispatch failures propagate with the phase name instead of
// being discarded at the call site.

#include <montage/scope.hpp>
#include <refrain/error.hpp>
#include <refrain/kernel/service_registry.hpp>

#include <boost/ut.hpp>

#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace refrain::server {

/// Defined in the server runtime translation unit; declared here so the
/// regression test can reach the dispatch wrapper directly.
[[nodiscard]] auto
dispatch_server_tick_hook(montage::scope &scope, std::string_view phase,
                          montage::dispatch_payload payload = {}) -> status;

} // namespace refrain::server

namespace {

using boost::ut::expect;
using boost::ut::suite;
using namespace boost::ut::literals;
using namespace refrain;
using namespace refrain::kernel;
using namespace montage;

suite<"server/tick-hook-status"> tick_hook_status_tests = [] {
    "a successful tick hook returns success"_test = [] {
        service_registry registry;
        scope root{registry};
        std::vector<std::string> seen{};
        auto registered{root.register_tick_hook(
            "world_publish", 0,
            [&seen](dispatch_payload &, std::function<status()>) -> status {
                seen.emplace_back("published");
                return status_ok();
            },
            "test")};
        expect(static_cast<bool>(registered));
        expect(server::dispatch_server_tick_hook(root, "world_publish")
                   .has_value());
        expect(seen == std::vector<std::string>{"published"});
        expect(server::dispatch_server_tick_hook(root, "unused_phase")
                   .has_value());
    };

    "a failing tick hook propagates its code and identifies the phase"_test =
        [] {
            service_registry registry;
            scope root{registry};
            auto registered{root.register_tick_hook(
                "chunk_tick", 0,
                [](dispatch_payload &, std::function<status()>) -> status {
                    return std::unexpected{make_error(error_code::io_error,
                                                      "hook failed on disk")};
                },
                "test")};
            expect(static_cast<bool>(registered));
            auto dispatched{
                server::dispatch_server_tick_hook(root, "chunk_tick")};
            expect(!dispatched.has_value());
            if (!dispatched) {
                expect(dispatched.error().code == error_code::io_error);
                expect(dispatched.error().message.find("chunk_tick") !=
                       std::string::npos);
                expect(dispatched.error().message.find("hook failed on disk") !=
                       std::string::npos);
            }
        };

    "a failing tick hook does not prevent other hooks from running"_test = [] {
        service_registry registry;
        scope root{registry};
        std::vector<std::string> seen{};
        const auto handler = [&seen](std::string label, bool fail) {
            return [&seen, label = std::move(label), fail](
                       dispatch_payload &, std::function<status()>) -> status {
                seen.push_back(label);
                if (fail) {
                    return std::unexpected{
                        make_error(error_code::unsupported, "hook rejected")};
                }
                return status_ok();
            };
        };
        auto first{root.register_tick_hook("world_time", 10,
                                           handler("first", true), "a")};
        auto second{root.register_tick_hook("world_time", 1,
                                            handler("second", false), "b")};
        expect(static_cast<bool>(first) && static_cast<bool>(second));
        auto dispatched{server::dispatch_server_tick_hook(root, "world_time")};
        expect(!dispatched.has_value());
        expect(seen == std::vector<std::string>{"first", "second"});
        if (!dispatched) {
            expect(dispatched.error().code == error_code::unsupported);
            expect(dispatched.error().message.find("world_time") !=
                   std::string::npos);
        }
    };
};

} // namespace
