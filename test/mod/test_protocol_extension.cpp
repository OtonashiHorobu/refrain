// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// The production protocol provider exposes the `tab_codec` extension through
// the generated query slot. This test binds it through the same host/service
// path runtime uses and checks the encoded tab packet body.

#include <refrain/builtin/image.hpp>
#include <refrain/contracts/services/net_protocol.hpp>
#include <refrain/mod/discovery.hpp>
#include <refrain/mod/gamepack.hpp>
#include <refrain/mod/host.hpp>
#include <refrain/net/base.hpp>
#include <refrain/protocol/current.hpp>

#include <boost/ut.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

#include <fmt/format.h>

namespace {

using boost::ut::expect;
using boost::ut::suite;
using namespace boost::ut::literals;

namespace mod = refrain::mod;
namespace net_protocol = refrain::services::net_protocol;

/// The instance name the production protocol provider registers itself under.
/// Derived from the contract's protocol number so a composition that binds a
/// different name cannot pass while the provider stays unfindable at runtime.
[[nodiscard]] auto declared_protocol_instance() -> std::string {
    return fmt::format("java_{}", refrain::protocol::protocol_number);
}

[[nodiscard]] auto builtin_bytes() -> std::span<const std::byte> {
    return std::span<const std::byte>{refrain::builtin::image_data(),
                                      refrain::builtin::image_size()};
}

suite protocol_extension_tests = [] {
    "the declared protocol instance matches the contract's protocol number"_test =
        [] {
            // The composition names the protocol provider instance after the
            // wire version it serves, and the provider registers under the same
            // derived name. Pinning the manifest to the contract here keeps the
            // runtime lookup from silently selecting an instance no provider
            // registers and the provider from registering a name no
            // composition selects.
            auto spec{mod::load_gamepack_spec(std::string{REFRAIN_SOURCE_DIR} +
                                                  "/gamepack/gamepack.toml",
                                              "server")};
            expect(static_cast<bool>(spec));
            if (!spec) {
                return;
            }
            const mod::provider_binding *binding{nullptr};
            for (const auto &candidate : spec->providers) {
                if (candidate.service == "protocol") {
                    binding = &candidate;
                    break;
                }
            }
            expect(binding != nullptr);
            if (binding == nullptr) {
                return;
            }
            const auto expected{declared_protocol_instance()};
            expect(binding->default_instance == expected);
            expect(binding->instances.size() == 1U);
            for (const auto &instance : binding->instances) {
                expect(instance.name == expected);
            }

            mod::host host{};
            auto plan{mod::preview_composition(*spec)};
            expect(static_cast<bool>(plan));
            if (!plan) {
                return;
            }
            auto loaded{host.load(*plan, builtin_bytes())};
            expect(static_cast<bool>(loaded))
                << (loaded ? std::string{"load ok"} : loaded.error().message);
            if (!loaded) {
                return;
            }
            // The name the composition selects is the name the provider
            // published, and no other protocol instance exists to fall back to.
            const auto provider_info{host.services().active_provider(
                "refrain:net.protocol", expected)};
            expect(provider_info.has_value());
            const auto other{host.services().active_provider(
                "refrain:net.protocol", expected + "_other")};
            expect(!other.has_value());
        };

    "protocol/provider exposes a working tab_codec extension"_test = [] {
        auto spec{mod::load_gamepack_spec(std::string{REFRAIN_SOURCE_DIR} +
                                              "/gamepack/gamepack.toml",
                                          "server")};
        expect(static_cast<bool>(spec));
        if (!spec) {
            return;
        }
        auto plan{mod::preview_composition(*spec)};
        expect(static_cast<bool>(plan));
        if (!plan) {
            return;
        }
        mod::host host{};
        auto loaded{host.load(*plan, builtin_bytes())};
        expect(static_cast<bool>(loaded))
            << (loaded ? std::string{"load ok"} : loaded.error().message);
        if (!loaded) {
            return;
        }
        // The instance is taken from the composition the test just loaded, so
        // the extension path is exercised under the name operators select; the
        // separate agreement test below pins that name to the contract.
        const mod::provider_binding *binding{nullptr};
        for (const auto &candidate : spec->providers) {
            if (candidate.service == "protocol") {
                binding = &candidate;
                break;
            }
        }
        expect(binding != nullptr);
        if (binding == nullptr) {
            return;
        }
        const auto instance{binding->default_instance};
        const auto provider_info{
            host.services().active_provider("refrain:net.protocol", instance)};
        expect(provider_info.has_value());
        if (!provider_info || provider_info->instance == nullptr) {
            return;
        }
        const auto *api{
            static_cast<const mod::provider_api *>(provider_info->instance)};
        expect(api->vtable != nullptr);
        if (api->vtable == nullptr) {
            return;
        }
        const net_protocol::provider provider{
            *static_cast<const refrain_services_net_protocol_vtable *>(
                api->vtable),
            api->self};
        auto codec{provider.extension<net_protocol::tab_codec>()};
        expect(codec.has_value());
        if (!codec) {
            return;
        }
        provider.create_connection(7);
        expect(provider.transition(
                   7, net_protocol::protocol_event::login_request) ==
               net_protocol::connection_state::login);
        expect(provider.transition(
                   7, net_protocol::protocol_event::login_acknowledged) ==
               net_protocol::connection_state::configuration);
        expect(
            provider.transition(
                7, net_protocol::protocol_event::configuration_acknowledged) ==
            net_protocol::connection_state::play);
        provider.notify_state(7, net_protocol::connection_state::play);
        expect(provider.state_of(refrain::core::connection{7}) ==
               net_protocol::connection_state::play);
        provider.close_connection(7);
        expect(provider.state_of(refrain::core::connection{7}) ==
               net_protocol::connection_state::handshake);

        auto packet{net_protocol::make_encoded_packet()};
        const auto encoded{codec->encode_tab("Header", "Footer", packet)};
        expect(encoded.has_value());
        if (!encoded) {
            return;
        }
        const auto bytes{refrain::contracts::as_bytes(packet.data)};
        refrain::net::reader reader{std::span<const std::byte>{
            reinterpret_cast<const std::byte *>(bytes.data()), bytes.size()}};
        const auto packet_id{reader.read_varint()};
        expect(packet_id.has_value());
        if (packet_id) {
            expect(*packet_id == 125U); // play/clientbound tab_list
        }
    };
};

} // namespace
