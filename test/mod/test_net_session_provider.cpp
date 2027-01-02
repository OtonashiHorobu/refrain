// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// `refrain:net.session` provider: offline profiles are deterministic and
// available without any network access.

#include <refrain/builtin/image.hpp>
#include <refrain/contracts/services/net_session.hpp>
#include <refrain/mod/discovery.hpp>
#include <refrain/mod/gamepack.hpp>
#include <refrain/mod/host.hpp>

#include <boost/ut.hpp>

#include <cstddef>
#include <span>
#include <string>

namespace {

using boost::ut::expect;
using boost::ut::suite;
using namespace boost::ut::literals;

namespace mod = refrain::mod;
namespace net_session = refrain::services::net_session;

[[nodiscard]] auto builtin_bytes() -> std::span<const std::byte> {
    return std::span<const std::byte>{refrain::builtin::image_data(),
                                      refrain::builtin::image_size()};
}

[[nodiscard]] auto load_default_host(mod::host &host) -> bool {
    auto spec{mod::load_gamepack_spec(
        std::string{REFRAIN_SOURCE_DIR} + "/gamepack/gamepack.toml", "server")};
    expect(static_cast<bool>(spec));
    if (!spec) {
        return false;
    }
    auto plan{mod::preview_composition(*spec)};
    expect(static_cast<bool>(plan));
    if (!plan) {
        return false;
    }
    auto loaded{host.load(*plan, builtin_bytes())};
    expect(static_cast<bool>(loaded))
        << (loaded ? std::string{"load ok"} : loaded.error().message);
    return static_cast<bool>(loaded);
}

[[nodiscard]] auto
bind_session(refrain::mod::host &host,
             const refrain_services_net_session_vtable *&table, void *&self)
    -> bool {
    const auto provider_info{
        host.services().active_provider("refrain:net.session")};
    expect(provider_info.has_value());
    if (!provider_info || provider_info->instance == nullptr) {
        return false;
    }
    const auto *api{
        static_cast<const mod::provider_api *>(provider_info->instance)};
    expect(api->vtable != nullptr);
    if (api->vtable == nullptr) {
        return false;
    }
    table =
        static_cast<const refrain_services_net_session_vtable *>(api->vtable);
    self = api->self;
    return true;
}

suite net_session_provider_tests = [] {
    "session/provider resolves an offline profile"_test = [] {
        mod::host host{};
        if (!load_default_host(host)) {
            return;
        }
        const refrain_services_net_session_vtable *table{nullptr};
        void *self{nullptr};
        if (!bind_session(host, table, self)) {
            return;
        }
        const net_session::provider session{*table, self};
        auto profile{net_session::make_session_profile()};
        const auto offline{session.offline_profile("Alice", profile)};
        expect(offline.has_value());
        if (!offline) {
            return;
        }
        expect(refrain::contracts::as_string_view(profile.id) ==
               "10920508-d5d8-3eed-93d2-92f193afe7d7");
        expect(refrain::contracts::as_string_view(profile.name) == "Alice");
    };
    "session/provider preserves contract codes on menu and profile failures"_test =
        [] {
            const auto expect_failure = [](const auto &result,
                                           net_session::session_error expected,
                                           const char *label) {
                const std::string context =
                    std::string{label} + " code=" +
                    std::to_string(static_cast<std::int32_t>(
                        result ? refrain::error_code::success
                               : result.error().code));
                expect(!result.has_value()) << context;
                if (!result) {
                    expect(result.error() == expected) << context;
                    expect(refrain::error_segment(result.error().code) ==
                           net_session::session_error_domain.segment)
                        << context;
                    expect(result.error().message ==
                           net_session::session_error_domain.failure(expected)
                               .message)
                        << context + " message=" + result.error().message;
                }
            };
            mod::host host{};
            if (!load_default_host(host)) {
                return;
            }
            const refrain_services_net_session_vtable *table{nullptr};
            void *self{nullptr};
            if (!bind_session(host, table, self)) {
                return;
            }
            const net_session::provider session{*table, self};
            auto profile{net_session::make_session_profile()};
            expect_failure(session.offline_profile("", profile),
                           net_session::session_error::invalid_argument,
                           "offline_profile");
            const auto opened{session.menu_open(987654, 0)};
            expect(opened.has_value());
            if (opened) {
                expect_failure(session.menu_open(987654, 0),
                               net_session::session_error::already_open,
                               "duplicate menu_open");
                expect_failure(
                    session.menu_set_slot(*opened, 40000, "stone", 1),
                    net_session::session_error::invalid_argument,
                    "wide menu_set_slot");
                expect(session.menu_close(*opened).has_value());
            }
            expect_failure(session.menu_open(987655, 1),
                           net_session::session_error::unsupported,
                           "unknown container");
            expect_failure(session.menu_close(net_session::session_menu{}),
                           net_session::session_error::not_found,
                           "default menu_close");
            expect_failure(session.menu_set_slot(net_session::session_menu{}, 9,
                                                 "stone", 1),
                           net_session::session_error::not_found,
                           "default menu_set_slot");
        };
};

} // namespace
