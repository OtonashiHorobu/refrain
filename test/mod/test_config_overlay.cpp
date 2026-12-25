// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/app/composition.hpp>
#include <refrain/app/composition_scope.hpp>
#include <refrain/mod/config_overlay.hpp>
#include <refrain/mod/discovery.hpp>
#include <refrain/mod/host.hpp>
#include <refrain/mod/manifest.hpp>
#include <refrain/mod/static_mod.hpp>
#include <refrain/server/server_wiring.hpp>

#include "support/scratch_directory.hpp"

#include <boost/ut.hpp>
#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace boost::ut;
using namespace refrain;

namespace overlay = refrain::mod;

/// A submod whose configuration is validated against the generated
/// `refrain::core::block_pos` schema (fields x, y, z of type i32).
constexpr std::string_view block_pos_schema{"refrain::core::block_pos"};

[[nodiscard]] auto make_layer(overlay::config_layer_kind kind,
                              std::string_view text)
    -> result<overlay::config_layer> {
    return overlay::parse_config_layer(kind, text, "test-layer.toml");
}

[[nodiscard]] auto plain_submod(std::string id) -> montage::submod_descriptor {
    return montage::submod_descriptor{.id = std::move(id),
                                      .mod_id = std::move(id)};
}

suite<"mod/config-overlay"> config_overlay_tests = [] {
    "a later layer replaces the configuration table without deep merging"_test =
        [] {
            const auto distribution{
                make_layer(overlay::config_layer_kind::distribution,
                           "[submods.\"com.example.pos\"]\n"
                           "[submods.\"com.example.pos\".config]\n"
                           "x = 1\ny = 2\nz = 3\n")};
            expect(static_cast<bool>(distribution));
            if (!distribution) {
                return;
            }
            const auto world{make_layer(overlay::config_layer_kind::world,
                                        "[submods.\"com.example.pos\"]\n"
                                        "[submods.\"com.example.pos\".config]\n"
                                        "x = 9\ny = 8\nz = 7\n")};
            expect(static_cast<bool>(world));
            if (!world) {
                return;
            }
            std::vector<overlay::config_layer> layers{*distribution, *world};
            std::vector<montage::submod_descriptor> submods{
                montage::submod_descriptor{.id = "com.example.pos",
                                           .mod_id = "com.example.pos",
                                           .config_schema =
                                               std::string{block_pos_schema}}};
            auto built{overlay::config_overlay::build(layers, submods)};
            expect(static_cast<bool>(built));
            if (!built) {
                return;
            }
            const auto config{built->config("com.example.pos")};
            expect(config.has_value());
            if (config.has_value()) {
                // The world layer replaced the whole table: the distribution
                // y and z entries are replaced instead of being deep-merged.
                expect(config->find("y = 8") != std::string_view::npos);
                expect(config->find("z = 7") != std::string_view::npos);
                expect(config->find("x = 9") != std::string_view::npos);
            }
            expect(built->enabled("com.example.pos"));
        };

    "a later layer replaces the enable state as one unit"_test = [] {
        const auto distribution{
            make_layer(overlay::config_layer_kind::distribution,
                       "[submods.\"com.example.a\"]\nenabled = true\n")};
        const auto user{make_layer(overlay::config_layer_kind::user,
                                   "[submods.\"com.example.a\"]\n"
                                   "enabled = false\n")};
        expect(static_cast<bool>(distribution));
        expect(static_cast<bool>(user));
        if (!distribution || !user) {
            return;
        }
        std::vector<overlay::config_layer> layers{*distribution, *user};
        std::vector<montage::submod_descriptor> submods{
            plain_submod("com.example.a")};
        auto built{overlay::config_overlay::build(layers, submods)};
        expect(static_cast<bool>(built));
        if (!built) {
            return;
        }
        expect(!built->enabled("com.example.a"));
        // An unknown submod keeps the caller's fallback.
        expect(built->enabled("com.example.absent", true));
        expect(!built->enabled("com.example.absent", false));
    };

    "an invalid layer fails the whole overlay with its field path"_test = [] {
        const std::vector<std::pair<std::string_view, std::string_view>>
            invalid_layers{
                {"unknown top-level key", "gamespeed = 3\n"},
                {"unknown submod",
                 "[submods.\"com.example.absent\"]\nenabled = false\n"},
                {"unknown entry field",
                 "[submods.\"com.example.a\"]\nticks = 5\n"},
                {"non-boolean enabled",
                 "[submods.\"com.example.a\"]\nenabled = \"yes\"\n"},
                {"config type mismatch",
                 "[submods.\"com.example.a\"]\n"
                 "[submods.\"com.example.a\".config]\nx = \"no\"\n"},
                {"integer outside the field range",
                 "[submods.\"com.example.a\"]\n"
                 "[submods.\"com.example.a\".config]\nx = 2147483648\n"},
                {"missing required field",
                 "[submods.\"com.example.a\"]\n"
                 "[submods.\"com.example.a\".config]\nx = 1\n"},
        };
        for (const auto &[label, text] : invalid_layers) {
            auto layer{make_layer(overlay::config_layer_kind::server, text)};
            expect(static_cast<bool>(layer))
                << label << ": layer parsing must succeed";
            if (!layer) {
                continue;
            }
            std::vector<overlay::config_layer> layers{*layer};
            std::vector<montage::submod_descriptor> submods{
                montage::submod_descriptor{.id = "com.example.a",
                                           .mod_id = "com.example.a",
                                           .config_schema =
                                               std::string{block_pos_schema}},
                plain_submod("com.example.b")};
            auto built{overlay::config_overlay::build(layers, submods)};
            expect(!built.has_value()) << label << ": overlay must fail";
            if (built) {
                continue;
            }
            const auto &message{built.error().message};
            expect(built.error().code == error_code::invalid_argument) << label;
            expect(message.find("config layer 'server'") != std::string::npos)
                << label << ": " << message;
            if (label == "unknown top-level key") {
                expect(message.find("gamespeed") != std::string::npos) << label;
            }
            if (label == "unknown submod") {
                expect(message.find("com.example.absent") != std::string::npos)
                    << label;
            }
            if (label == "config type mismatch") {
                expect(message.find("submods.com.example.a.config.x") !=
                       std::string::npos)
                    << label << ": " << message;
            }
            if (label == "integer outside the field range") {
                expect(message.find("[-2147483648, 2147483647]") !=
                       std::string::npos)
                    << label << ": " << message;
            }
            if (label == "missing required field") {
                expect(message.find("submods.com.example.a.config.y: missing "
                                    "required field") != std::string::npos)
                    << label << ": " << message;
            }
        }

        // A config table for a submod without a schema fails as a whole.
        auto schemaless{
            make_layer(overlay::config_layer_kind::server,
                       "[submods.\"com.example.a\"]\n"
                       "[submods.\"com.example.a\".config]\nx = 1\n")};
        expect(static_cast<bool>(schemaless));
        if (!schemaless) {
            return;
        }
        std::vector<overlay::config_layer> layers{*schemaless};
        std::vector<montage::submod_descriptor> submods{
            plain_submod("com.example.a")};
        auto built{overlay::config_overlay::build(layers, submods)};
        expect(!built.has_value());
        if (built) {
            return;
        }
        expect(built.error().message.find("no configuration schema") !=
               std::string::npos)
            << built.error().message;
    };

    "one invalid layer discards the state of every valid layer"_test = [] {
        const auto distribution{
            make_layer(overlay::config_layer_kind::distribution,
                       "[submods.\"com.example.a\"]\nenabled = false\n")};
        const auto broken{
            make_layer(overlay::config_layer_kind::world,
                       "[submods.\"com.example.a\"]\n"
                       "[submods.\"com.example.a\".config]\ny = \"no\"\n")};
        expect(static_cast<bool>(distribution));
        expect(static_cast<bool>(broken));
        if (!distribution || !broken) {
            return;
        }
        std::vector<overlay::config_layer> layers{*distribution, *broken};
        std::vector<montage::submod_descriptor> submods{
            montage::submod_descriptor{.id = "com.example.a",
                                       .mod_id = "com.example.a",
                                       .config_schema =
                                           std::string{block_pos_schema}}};
        auto built{overlay::config_overlay::build(layers, submods)};
        expect(!built.has_value());
        if (built) {
            return;
        }
        // The failure names the broken world layer, not the valid one.
        expect(built.error().message.find("config layer 'world'") !=
               std::string::npos)
            << built.error().message;
        expect(built.error().message.find("submods.com.example.a.config.y") !=
               std::string::npos)
            << built.error().message;
    };

    "a duplicate layer kind is rejected"_test = [] {
        const auto first{make_layer(overlay::config_layer_kind::world,
                                    "[submods.\"com.example.a\"]\n"
                                    "enabled = false\n")};
        const auto second{
            make_layer(overlay::config_layer_kind::world,
                       "[submods.\"com.example.a\"]\nenabled = true\n")};
        expect(static_cast<bool>(first));
        expect(static_cast<bool>(second));
        if (!first || !second) {
            return;
        }
        std::vector<overlay::config_layer> layers{*first, *second};
        std::vector<montage::submod_descriptor> submods{
            plain_submod("com.example.a")};
        auto built{overlay::config_overlay::build(layers, submods)};
        expect(!built.has_value());
        if (built) {
            return;
        }
        expect(built.error().message.find("duplicate layer 'world'") !=
               std::string::npos)
            << built.error().message;
    };

    "the canonical text carries only effective deviations"_test = [] {
        std::vector<montage::submod_descriptor> submods{
            plain_submod("com.example.a"), plain_submod("com.example.b")};
        // A shadowed layer changes nothing effective: distribution disables
        // the submod and the server layer re-enables it.
        const auto shadowed_out{
            make_layer(overlay::config_layer_kind::distribution,
                       "[submods.\"com.example.a\"]\nenabled = false\n")};
        const auto shadowed_in{
            make_layer(overlay::config_layer_kind::server,
                       "[submods.\"com.example.a\"]\nenabled = true\n")};
        expect(static_cast<bool>(shadowed_out));
        expect(static_cast<bool>(shadowed_in));
        if (!shadowed_out || !shadowed_in) {
            return;
        }
        std::vector<overlay::config_layer> shadowed_layers{*shadowed_out,
                                                           *shadowed_in};
        auto shadowed{overlay::config_overlay::build(shadowed_layers, submods)};
        expect(static_cast<bool>(shadowed));
        if (!shadowed) {
            return;
        }
        expect(shadowed->enabled("com.example.a"));
        expect(shadowed->canonical_text().empty());
        expect(shadowed->config("com.example.a") == std::nullopt);

        // An effective deviation appears in the canonical text.
        const auto effective{
            make_layer(overlay::config_layer_kind::user,
                       "[submods.\"com.example.b\"]\nenabled = false\n")};
        expect(static_cast<bool>(effective));
        if (!effective) {
            return;
        }
        std::vector<overlay::config_layer> changed_layers{
            *shadowed_out, *shadowed_in, *effective};
        auto changed{overlay::config_overlay::build(changed_layers, submods)};
        expect(static_cast<bool>(changed));
        if (!changed) {
            return;
        }
        const auto text{changed->canonical_text()};
        expect(text.find("layer-order distribution,server,world,user") !=
               std::string::npos);
        expect(text.find("submod com.example.b enabled 0") !=
               std::string::npos);
        // The re-enabled submod a is not an effective deviation.
        expect(text.find("com.example.a") == std::string::npos);
    };

    "the composition digest changes only when the effective composition "
    "changes"_test = [] {
        mod::static_mod_registry static_registry{};
        mod::host host{static_registry};
        const auto baseline{host.composition_digest()};
        expect(!baseline.empty());

        // An overlay without effective deviations leaves the digest alone.
        const auto shadowed_out{
            make_layer(overlay::config_layer_kind::distribution,
                       "[submods.\"com.example.a\"]\nenabled = false\n")};
        const auto shadowed_in{
            make_layer(overlay::config_layer_kind::server,
                       "[submods.\"com.example.a\"]\nenabled = true\n")};
        expect(static_cast<bool>(shadowed_out));
        expect(static_cast<bool>(shadowed_in));
        if (!shadowed_out || !shadowed_in) {
            return;
        }
        std::vector<overlay::config_layer> shadowed_layers{*shadowed_out,
                                                           *shadowed_in};
        std::vector<montage::submod_descriptor> submods{
            plain_submod("com.example.a")};
        auto shadowed{overlay::config_overlay::build(shadowed_layers, submods)};
        expect(static_cast<bool>(shadowed));
        if (!shadowed) {
            return;
        }
        host.set_config_overlay(*shadowed);
        expect(host.composition_digest() == baseline);

        // A real deviation changes the digest.
        const auto effective{
            make_layer(overlay::config_layer_kind::world,
                       "[submods.\"com.example.a\"]\nenabled = false\n")};
        expect(static_cast<bool>(effective));
        if (!effective) {
            return;
        }
        std::vector<overlay::config_layer> layers{*shadowed_out, *shadowed_in,
                                                  *effective};
        auto changed{overlay::config_overlay::build(layers, submods)};
        expect(static_cast<bool>(changed));
        if (!changed) {
            return;
        }
        host.set_config_overlay(*changed);
        const auto with_overlay{host.composition_digest()};
        expect(with_overlay != baseline);

        // Clearing the overlay restores the baseline digest.
        host.clear_config_overlay();
        expect(host.composition_digest() == baseline);
        expect(host.config_overlay_text().empty());
    };

    "the composition digest check fails closed on a mismatch"_test = [] {
        expect(overlay::verify_composition_digest("abc", "abc").has_value());
        auto mismatch{overlay::verify_composition_digest("abc", "def")};
        expect(!mismatch.has_value());
        if (!mismatch) {
            expect(mismatch.error().code == error_code::version_mismatch);
            expect(mismatch.error().message.find("abc") != std::string::npos);
            expect(mismatch.error().message.find("def") != std::string::npos);
        }
    };

    "mounting skips a disabled submod and passes the effective config"_test =
        [] {
            kernel::service_registry registry{};
            app::composition_scope composed{registry};
            std::vector<std::string> applied{};
            const auto apply = [&applied](montage::scope &,
                                          std::string_view config) -> status {
                applied.emplace_back(config);
                return status_ok();
            };
            const auto overlay_layer{
                make_layer(overlay::config_layer_kind::server,
                           "[submods.\"com.example.on\"]\n"
                           "enabled = true\n"
                           "[submods.\"com.example.on\".config]\n"
                           "x = 5\ny = 6\nz = 7\n"
                           "[submods.\"com.example.off\"]\n"
                           "enabled = false\n")};
            expect(static_cast<bool>(overlay_layer));
            if (!overlay_layer) {
                return;
            }
            std::vector<overlay::config_layer> layers{*overlay_layer};
            std::vector<montage::submod_descriptor> submods{
                montage::submod_descriptor{.id = "com.example.on",
                                           .mod_id = "com.example.on",
                                           .config_schema =
                                               std::string{block_pos_schema},
                                           .apply = apply},
                montage::submod_descriptor{.id = "com.example.off",
                                           .mod_id = "com.example.off",
                                           .apply = apply}};
            auto built{overlay::config_overlay::build(layers, submods)};
            expect(static_cast<bool>(built));
            if (!built) {
                return;
            }
            composed.set_config_overlay(*built);
            expect(composed.mount_submods(submods).has_value());
            expect(composed.activate().has_value());
            // The disabled submod never applied; the enabled one received the
            // effective overlay configuration instead of the empty default.
            expect(applied.size() == 1U);
            if (applied.size() == 1U) {
                expect(applied[0].find("x = 5") != std::string::npos)
                    << applied[0];
            }
        };

    "the four layers apply in fixed precedence regardless of input order"_test =
        [] {
            const auto distribution{
                make_layer(overlay::config_layer_kind::distribution,
                           "[submods.\"com.example.pos\"]\n"
                           "[submods.\"com.example.pos\".config]\n"
                           "x = 1\ny = 0\nz = 0\n")};
            const auto server{
                make_layer(overlay::config_layer_kind::server,
                           "[submods.\"com.example.pos\"]\n"
                           "[submods.\"com.example.pos\".config]\n"
                           "x = 2\ny = 0\nz = 0\n")};
            const auto world{make_layer(overlay::config_layer_kind::world,
                                        "[submods.\"com.example.pos\"]\n"
                                        "[submods.\"com.example.pos\".config]\n"
                                        "x = 3\ny = 0\nz = 0\n")};
            const auto user{make_layer(overlay::config_layer_kind::user,
                                       "[submods.\"com.example.pos\"]\n"
                                       "[submods.\"com.example.pos\".config]\n"
                                       "x = 4\ny = 0\nz = 0\n")};
            expect(static_cast<bool>(distribution));
            expect(static_cast<bool>(server));
            expect(static_cast<bool>(world));
            expect(static_cast<bool>(user));
            if (!distribution || !server || !world || !user) {
                return;
            }
            std::vector<montage::submod_descriptor> submods{
                montage::submod_descriptor{.id = "com.example.pos",
                                           .mod_id = "com.example.pos",
                                           .config_schema =
                                               std::string{block_pos_schema}}};
            for (const auto &order :
                 {std::vector<int>{0, 1, 2, 3}, std::vector<int>{3, 1, 0, 2},
                  std::vector<int>{2, 3, 1, 0}}) {
                const std::array<const overlay::config_layer *, 4> all{
                    &*distribution, &*server, &*world, &*user};
                std::vector<overlay::config_layer> layers{};
                for (const auto index : order) {
                    layers.push_back(*all[static_cast<std::size_t>(index)]);
                }
                auto built{overlay::config_overlay::build(layers, submods)};
                expect(static_cast<bool>(built));
                if (!built) {
                    continue;
                }
                const auto config{built->config("com.example.pos")};
                expect(config.has_value());
                if (config.has_value()) {
                    expect(config->find("x = 4") != std::string_view::npos)
                        << *config;
                }
            }
        };

    "the digest depends on effective state and not on the layer that set "
    "it"_test = [] {
        mod::static_mod_registry static_registry{};
        mod::host host{static_registry};
        const auto baseline{host.composition_digest()};
        std::vector<montage::submod_descriptor> submods{
            montage::submod_descriptor{.id = "com.example.pos",
                                       .mod_id = "com.example.pos",
                                       .config_schema =
                                           std::string{block_pos_schema}}};
        const auto build_with = [&submods](overlay::config_layer_kind kind,
                                           std::string_view text) {
            auto layer{make_layer(kind, text)};
            expect(static_cast<bool>(layer));
            if (!layer) {
                return result<overlay::config_overlay>{
                    std::unexpected{make_error(error_code::invalid_argument,
                                               "layer parse failed")}};
            }
            std::vector<overlay::config_layer> layers{*layer};
            return overlay::config_overlay::build(layers, submods);
        };
        auto from_distribution{
            build_with(overlay::config_layer_kind::distribution,
                       "[submods.\"com.example.pos\"]\n"
                       "[submods.\"com.example.pos\".config]\n"
                       "x = 1\ny = 2\nz = 3\n")};
        auto from_user{build_with(overlay::config_layer_kind::user,
                                  "[submods.\"com.example.pos\"]\n"
                                  "[submods.\"com.example.pos\".config]\n"
                                  "x = 1\ny = 2\nz = 3\n")};
        auto changed{build_with(overlay::config_layer_kind::user,
                                "[submods.\"com.example.pos\"]\n"
                                "[submods.\"com.example.pos\".config]\n"
                                "x = 2\ny = 2\nz = 3\n")};
        expect(static_cast<bool>(from_distribution));
        expect(static_cast<bool>(from_user));
        expect(static_cast<bool>(changed));
        if (!from_distribution || !from_user || !changed) {
            return;
        }
        // The same effective configuration yields the same canonical text and
        // digest whichever layer supplied it.
        expect(from_distribution->canonical_text() ==
               from_user->canonical_text());
        host.set_config_overlay(*from_distribution);
        const auto first_digest{host.composition_digest()};
        expect(first_digest != baseline);
        host.set_config_overlay(*from_user);
        expect(host.composition_digest() == first_digest);
        // A different effective configuration changes the digest.
        host.set_config_overlay(*changed);
        expect(host.composition_digest() != first_digest);
    };

    "a configuration schema that is not a generated type fails with its "
    "field path"_test = [] {
        auto layer{make_layer(overlay::config_layer_kind::server,
                              "[submods.\"com.example.pos\"]\n"
                              "[submods.\"com.example.pos\".config]\n"
                              "x = 1\n")};
        expect(static_cast<bool>(layer));
        if (!layer) {
            return;
        }
        std::vector<overlay::config_layer> layers{*layer};
        std::vector<montage::submod_descriptor> submods{
            montage::submod_descriptor{.id = "com.example.pos",
                                       .mod_id = "com.example.pos",
                                       .config_schema = "schema/unknown.rsc"}};
        auto built{overlay::config_overlay::build(layers, submods)};
        expect(!built.has_value());
        if (!built) {
            const auto &message{built.error().message};
            expect(message.find("submods.com.example.pos.config") !=
                   std::string::npos)
                << message;
            expect(message.find("schema/unknown.rsc") != std::string::npos)
                << message;
            expect(message.find("not a generated type") != std::string::npos)
                << message;
        }
    };

    "a real schema resource path validates the configuration table"_test = [] {
        constexpr std::string_view schema_path{
            "schema/protocol/777/handshake_serverbound.rsc"};
        std::vector<montage::submod_descriptor> submods{
            montage::submod_descriptor{.id = "com.example.handshake",
                                       .mod_id = "com.example.handshake",
                                       .config_schema =
                                           std::string{schema_path}}};
        auto valid{make_layer(overlay::config_layer_kind::server,
                              "[submods.\"com.example.handshake\"]\n"
                              "[submods.\"com.example.handshake\".config]"
                              "\nprotocol = 777\nhost = \"localhost\"\n"
                              "port = 25565\nnext = 2\n")};
        expect(static_cast<bool>(valid));
        if (!valid) {
            return;
        }
        std::vector<overlay::config_layer> layers{*valid};
        auto built{overlay::config_overlay::build(layers, submods)};
        expect(static_cast<bool>(built));
        if (built) {
            const auto config{built->config("com.example.handshake")};
            expect(config.has_value());
            if (config.has_value()) {
                expect(config->find("port = 25565") != std::string_view::npos)
                    << *config;
            }
        }

        auto invalid{make_layer(overlay::config_layer_kind::server,
                                "[submods.\"com.example.handshake\"]\n"
                                "[submods.\"com.example.handshake\".config]"
                                "\nport = 70000\n")};
        expect(static_cast<bool>(invalid));
        if (!invalid) {
            return;
        }
        std::vector<overlay::config_layer> bad_layers{*invalid};
        auto rejected{overlay::config_overlay::build(bad_layers, submods)};
        expect(!rejected.has_value());
        if (!rejected) {
            expect(rejected.error().message.find(
                       "submods.com.example.handshake.config.port") !=
                   std::string::npos)
                << rejected.error().message;
        }

        // A schema file declaring several types is ambiguous and fails
        // closed instead of picking one arbitrarily.
        std::vector<montage::submod_descriptor> ambiguous{
            montage::submod_descriptor{.id = "com.example.handshake",
                                       .mod_id = "com.example.handshake",
                                       .config_schema =
                                           "schema/storage/chunk.rsc"}};
        auto ambiguous_result{
            overlay::config_overlay::build(bad_layers, ambiguous)};
        expect(!ambiguous_result.has_value());

        // A multi-type schema file is addressable with an explicit selector.
        std::vector<montage::submod_descriptor> selected{
            montage::submod_descriptor{
                .id = "com.example.pos",
                .mod_id = "com.example.pos",
                .config_schema =
                    "schema/storage/chunk.rsc#refrain::storage::block_pos"}};
        auto selected_layer{make_layer(overlay::config_layer_kind::server,
                                       "[submods.\"com.example.pos\"]\n"
                                       "[submods.\"com.example.pos\".config]\n"
                                       "x = 1\ny = 2\nz = 3\n")};
        expect(static_cast<bool>(selected_layer));
        if (!selected_layer) {
            return;
        }
        std::vector<overlay::config_layer> selected_layers{*selected_layer};
        auto selected_result{
            overlay::config_overlay::build(selected_layers, selected)};
        expect(static_cast<bool>(selected_result));
        if (selected_result) {
            expect(selected_result->config("com.example.pos").has_value());
        }
    };

    "a manifest submod configuration schema validates through the overlay"_test =
        [] {
            auto parsed{
                mod::parse_mod_manifest(*core::config::document::parse_text(
                    "[mod]\nid = \"com.example.manifest\"\nversion = "
                    "\"1.0.0\"\nabi = 1\n\n"
                    "[submods.handshake]\nconfig = "
                    "\"schema/protocol/777/handshake_serverbound.rsc\"\n"))};
            expect(static_cast<bool>(parsed));
            if (!parsed) {
                return;
            }
            expect(parsed->submods.size() == 1U);
            auto configured{
                make_layer(overlay::config_layer_kind::user,
                           "[submods.\"com.example.manifest:handshake\"]\n"
                           "[submods.\"com.example.manifest:handshake\".config]"
                           "\nprotocol = 777\nhost = \"localhost\"\n"
                           "port = 25565\nnext = 2\n")};
            expect(static_cast<bool>(configured));
            if (!configured) {
                return;
            }
            std::vector<overlay::config_layer> layers{*configured};
            auto built{overlay::config_overlay::build(layers, parsed->submods)};
            expect(static_cast<bool>(built));
            if (built) {
                expect(built->config("com.example.manifest:handshake")
                           .has_value());
            }

            // A multi-type schema path without a selector fails at manifest
            // parse instead of silently picking a declaration.
            auto rejected{
                mod::parse_mod_manifest(*core::config::document::parse_text(
                    "[mod]\nid = \"com.example.manifest\"\nversion = "
                    "\"1.0.0\"\nabi = 1\n\n"
                    "[submods.chunk]\nconfig = "
                    "\"schema/storage/chunk.rsc\"\n"))};
            expect(!rejected.has_value());
            if (!rejected) {
                expect(rejected.error().message.find("path#<type-id>") !=
                       std::string::npos)
                    << rejected.error().message;
            }
            auto selected{
                mod::parse_mod_manifest(*core::config::document::parse_text(
                    "[mod]\nid = \"com.example.manifest\"\nversion = "
                    "\"1.0.0\"\nabi = 1\n\n"
                    "[submods.chunk]\nconfig = "
                    "\"schema/storage/chunk.rsc#refrain::storage::"
                    "block_pos\"\n"))};
            expect(static_cast<bool>(selected));
            if (selected) {
                expect(selected->submods.size() == 1U);
            }
        };

    "built-in server submods are addressable and skipped by the overlay"_test =
        [] {
            const auto descriptors{app::builtin_server_submod_descriptors()};
            const std::array<std::string_view, 7> builtin_ids{
                server::builtin_server_submod::console,
                server::builtin_server_submod::session,
                server::builtin_server_submod::status,
                server::builtin_server_submod::tab,
                server::builtin_server_submod::broadcast,
                server::builtin_server_submod::chunks,
                server::builtin_server_submod::commands};
            for (const auto id : builtin_ids) {
                const auto found{std::find_if(
                    descriptors.begin(), descriptors.end(),
                    [id](const montage::submod_descriptor &descriptor) {
                        return descriptor.id == id;
                    })};
                expect(found != descriptors.end()) << id;
            }
            std::vector<montage::submod_descriptor> submods{descriptors.begin(),
                                                            descriptors.end()};
            auto layer{
                make_layer(overlay::config_layer_kind::user,
                           "[submods.\"refrain.server.vanilla:console\"]\n"
                           "enabled = false\n")};
            expect(static_cast<bool>(layer));
            if (!layer) {
                return;
            }
            std::vector<overlay::config_layer> layers{*layer};
            auto built{overlay::config_overlay::build(layers, submods)};
            expect(static_cast<bool>(built));
            if (!built) {
                return;
            }
            kernel::service_registry registry{};
            app::composition_scope composed{registry};
            composed.set_config_overlay(*built);
            bool console_applied{false};
            bool session_applied{false};
            expect(composed
                       .mount_builtin(
                           "refrain.server.vanilla:console",
                           "refrain.server.vanilla",
                           [&console_applied](montage::scope &,
                                              std::string_view) -> status {
                               console_applied = true;
                               return status_ok();
                           })
                       .has_value());
            expect(composed
                       .mount_builtin(
                           "refrain.server.vanilla:session",
                           "refrain.server.vanilla",
                           [&session_applied](montage::scope &,
                                              std::string_view) -> status {
                               session_applied = true;
                               return status_ok();
                           })
                       .has_value());
            expect(composed.activate().has_value());
            expect(!console_applied);
            expect(session_applied);
            expect(composed.activations().find(
                       "refrain.server.vanilla:console") == nullptr);
            expect(composed.activations().find(
                       "refrain.server.vanilla:session") != nullptr);
        };

    "manifest submods of an external mod mount with overlay state"_test = [] {
        std::vector<montage::submod_descriptor> submods{
            montage::submod_descriptor{.id = "com.example.ext:alpha",
                                       .mod_id = "com.example.ext",
                                       .config_schema =
                                           std::string{block_pos_schema}},
            montage::submod_descriptor{.id = "com.example.ext:beta",
                                       .mod_id = "com.example.ext"}};
        auto layer{make_layer(overlay::config_layer_kind::user,
                              "[submods.\"com.example.ext:alpha\"]\n"
                              "[submods.\"com.example.ext:alpha\".config]\n"
                              "x = 1\ny = 2\nz = 3\n"
                              "[submods.\"com.example.ext:beta\"]\n"
                              "enabled = false\n")};
        expect(static_cast<bool>(layer));
        if (!layer) {
            return;
        }
        std::vector<overlay::config_layer> layers{*layer};
        auto built{overlay::config_overlay::build(layers, submods)};
        expect(static_cast<bool>(built));
        if (!built) {
            return;
        }
        kernel::service_registry registry{};
        core::config::store store{};
        app::composition_scope composed{registry, montage::affinity::current(),
                                        nullptr, &store};
        composed.set_config_overlay(*built);
        mod::loaded_mod external{};
        external.id = "com.example.ext";
        external.version = "1.0.0";
        external.external = true;
        external.submods = submods;
        expect(composed
                   .mount_external_mods(
                       std::span<const mod::loaded_mod>{&external, 1})
                   .has_value());
        expect(composed.activate().has_value());
        const auto *alpha{composed.activations().find("com.example.ext:alpha")};
        expect(alpha != nullptr);
        if (alpha != nullptr) {
            expect(alpha->config().find("x = 1") != std::string_view::npos);
            expect(alpha->state() == montage::activation_state::active);
        }
        expect(composed.activations().find("com.example.ext:beta") == nullptr);
        expect(composed.activations().find("com.example.ext") == nullptr);
    };

    "disabling a default external mod skips its activation"_test = [] {
        std::vector<montage::submod_descriptor> submods{
            plain_submod("com.example.ext")};
        auto layer{make_layer(overlay::config_layer_kind::user,
                              "[submods.\"com.example.ext\"]\n"
                              "enabled = false\n")};
        expect(static_cast<bool>(layer));
        if (!layer) {
            return;
        }
        std::vector<overlay::config_layer> layers{*layer};
        auto built{overlay::config_overlay::build(layers, submods)};
        expect(static_cast<bool>(built));
        if (!built) {
            return;
        }
        kernel::service_registry registry{};
        app::composition_scope composed{registry};
        composed.set_config_overlay(*built);
        mod::loaded_mod external{};
        external.id = "com.example.ext";
        external.version = "1.0.0";
        external.external = true;
        expect(composed
                   .mount_external_mods(
                       std::span<const mod::loaded_mod>{&external, 1})
                   .has_value());
        expect(composed.activate().has_value());
        expect(composed.activations().find("com.example.ext") == nullptr);
    };

    "a disabled submod configuration does not change the digest"_test = [] {
        std::vector<montage::submod_descriptor> submods{
            montage::submod_descriptor{.id = "com.example.a",
                                       .mod_id = "com.example.a",
                                       .config_schema =
                                           std::string{block_pos_schema}}};
        auto disabled{make_layer(overlay::config_layer_kind::user,
                                 "[submods.\"com.example.a\"]\n"
                                 "enabled = false\n")};
        auto disabled_with_config{
            make_layer(overlay::config_layer_kind::user,
                       "[submods.\"com.example.a\"]\n"
                       "enabled = false\n"
                       "[submods.\"com.example.a\".config]\n"
                       "x = 1\ny = 2\nz = 3\n")};
        expect(static_cast<bool>(disabled));
        expect(static_cast<bool>(disabled_with_config));
        if (!disabled || !disabled_with_config) {
            return;
        }
        std::vector<overlay::config_layer> plain_layers{*disabled};
        std::vector<overlay::config_layer> configured_layers{
            *disabled_with_config};
        auto plain{overlay::config_overlay::build(plain_layers, submods)};
        auto configured{
            overlay::config_overlay::build(configured_layers, submods)};
        expect(static_cast<bool>(plain));
        expect(static_cast<bool>(configured));
        if (!plain || !configured) {
            return;
        }
        expect(plain->digest() == configured->digest());
        expect(configured->canonical_text().find("config-bytes 0") !=
               std::string::npos);
        expect(configured->canonical_text().find("x = 1") == std::string::npos);
    };

    "generated schema validates identifier and optional uuid fields"_test = [] {
        std::vector<montage::submod_descriptor> submods{
            montage::submod_descriptor{
                .id = "com.example.cookie",
                .mod_id = "com.example.cookie",
                .config_schema = "refrain::protocol::v777::configuration::"
                                 "clientbound::cookie_request"},
            montage::submod_descriptor{
                .id = "com.example.pop",
                .mod_id = "com.example.pop",
                .config_schema = "refrain::protocol::v777::configuration::"
                                 "clientbound::resource_pack_pop"}};

        auto valid_identifier{
            make_layer(overlay::config_layer_kind::server,
                       "[submods.\"com.example.cookie\"]\n"
                       "[submods.\"com.example.cookie\".config]\n"
                       "key = \"minecraft:brand\"\n")};
        auto invalid_identifier{
            make_layer(overlay::config_layer_kind::server,
                       "[submods.\"com.example.cookie\"]\n"
                       "[submods.\"com.example.cookie\".config]\n"
                       "key = \"Minecraft:Brand\"\n")};
        auto missing_identifier{
            make_layer(overlay::config_layer_kind::server,
                       "[submods.\"com.example.cookie\"]\n"
                       "[submods.\"com.example.cookie\".config]\n")};
        expect(static_cast<bool>(valid_identifier));
        expect(static_cast<bool>(invalid_identifier));
        expect(static_cast<bool>(missing_identifier));
        if (!valid_identifier || !invalid_identifier || !missing_identifier) {
            return;
        }
        std::vector<overlay::config_layer> valid_layers{*valid_identifier};
        expect(static_cast<bool>(
            overlay::config_overlay::build(valid_layers, submods)));
        std::vector<overlay::config_layer> invalid_layers{*invalid_identifier};
        auto rejected{overlay::config_overlay::build(invalid_layers, submods)};
        expect(!rejected.has_value());
        if (!rejected) {
            expect(rejected.error().message.find(
                       "submods.com.example.cookie.config.key") !=
                   std::string::npos)
                << rejected.error().message;
        }
        std::vector<overlay::config_layer> missing_layers{*missing_identifier};
        auto missing{overlay::config_overlay::build(missing_layers, submods)};
        expect(!missing.has_value());
        if (!missing) {
            expect(missing.error().message.find("missing required field") !=
                   std::string::npos)
                << missing.error().message;
        }

        auto valid_uuid{
            make_layer(overlay::config_layer_kind::user,
                       "[submods.\"com.example.pop\"]\n"
                       "[submods.\"com.example.pop\".config]\n"
                       "id = \"12345678-1234-1234-1234-123456789abc\"\n")};
        auto invalid_uuid{make_layer(overlay::config_layer_kind::user,
                                     "[submods.\"com.example.pop\"]\n"
                                     "[submods.\"com.example.pop\".config]\n"
                                     "id = \"not-a-uuid\"\n")};
        auto omitted_uuid{make_layer(overlay::config_layer_kind::user,
                                     "[submods.\"com.example.pop\"]\n"
                                     "[submods.\"com.example.pop\".config]\n")};
        expect(static_cast<bool>(valid_uuid));
        expect(static_cast<bool>(invalid_uuid));
        expect(static_cast<bool>(omitted_uuid));
        if (!valid_uuid || !invalid_uuid || !omitted_uuid) {
            return;
        }
        std::vector<overlay::config_layer> uuid_layers{*valid_uuid};
        expect(static_cast<bool>(
            overlay::config_overlay::build(uuid_layers, submods)));
        std::vector<overlay::config_layer> bad_uuid_layers{*invalid_uuid};
        auto bad_uuid{overlay::config_overlay::build(bad_uuid_layers, submods)};
        expect(!bad_uuid.has_value());
        if (!bad_uuid) {
            expect(bad_uuid.error().message.find(
                       "submods.com.example.pop.config.id") !=
                   std::string::npos)
                << bad_uuid.error().message;
        }
        std::vector<overlay::config_layer> empty_layers{*omitted_uuid};
        expect(static_cast<bool>(
            overlay::config_overlay::build(empty_layers, submods)));
    };

    "the overlay digest enters the world lock identity and fails closed"_test =
        [] {
            std::vector<montage::submod_descriptor> submods{
                plain_submod("com.example.a")};
            auto layer{make_layer(overlay::config_layer_kind::user,
                                  "[submods.\"com.example.a\"]\n"
                                  "enabled = false\n")};
            expect(static_cast<bool>(layer));
            if (!layer) {
                return;
            }
            std::vector<overlay::config_layer> layers{*layer};
            auto built{overlay::config_overlay::build(layers, submods)};
            expect(static_cast<bool>(built));
            if (!built) {
                return;
            }
            mod::mod_lock baseline{};
            baseline.gamepack_id = "test.gamepack";
            baseline.gamepack_version = "1.0.0";
            const auto base_digest{baseline.fingerprint()};
            auto with_overlay{baseline};
            with_overlay.overlay_digest = built->digest();
            expect(with_overlay.fingerprint() != base_digest);
            expect(with_overlay.canonical_text().find(
                       "overlay=" + built->digest()) != std::string::npos);
            expect(with_overlay.to_toml().find("overlay = \"" +
                                               built->digest() + "\"") !=
                   std::string::npos);

            test_support::scratch_directory directory{};
            const auto lock_path{directory.path() / "mods.lock"};
            expect(mod::write_mod_lock(lock_path.string(), with_overlay)
                       .has_value());
            auto loaded{mod::read_mod_lock(lock_path.string())};
            expect(static_cast<bool>(loaded));
            if (loaded) {
                expect(loaded->overlay_digest == built->digest());
                expect(loaded->fingerprint() == with_overlay.fingerprint());
            }

            mod::static_mod_registry static_registry{};
            mod::host host{static_registry};
            auto mismatch{host.apply_config_overlay(*built, "deadbeef")};
            expect(!mismatch.has_value());
            if (!mismatch) {
                expect(mismatch.error().code == error_code::version_mismatch);
            }
            const auto before{host.composition_digest()};
            expect(
                host.apply_config_overlay(*built, built->digest()).has_value());
            expect(host.config_overlay_state() != nullptr);
            expect(host.composition_digest() != before);
        };

    "built-in server submod configuration validates through its generated "
    "schema"_test = [] {
        const auto descriptors{app::builtin_server_submod_descriptors()};
        expect(descriptors.size() == 7U);
        for (const auto &descriptor : descriptors) {
            expect(!descriptor.config_schema.empty()) << descriptor.id;
        }
        auto layer{
            make_layer(overlay::config_layer_kind::user,
                       "[submods.\"refrain.server.vanilla:console\"]\n"
                       "[submods.\"refrain.server.vanilla:console\".config]\n"
                       "register_command = false\n"
                       "[submods.\"refrain.server.vanilla:broadcast\"]\n"
                       "[submods.\"refrain.server.vanilla:broadcast\".config]\n"
                       "world_time_interval_ticks = 5\n")};
        expect(static_cast<bool>(layer));
        if (!layer) {
            return;
        }
        std::vector<overlay::config_layer> layers{*layer};
        auto built{overlay::config_overlay::build(layers, descriptors)};
        expect(static_cast<bool>(built));
        if (built) {
            expect(built->config("refrain.server.vanilla:console").has_value());
            expect(
                built->config("refrain.server.vanilla:broadcast").has_value());
        }
        auto invalid{
            make_layer(overlay::config_layer_kind::user,
                       "[submods.\"refrain.server.vanilla:console\"]\n"
                       "[submods.\"refrain.server.vanilla:console\".config]\n"
                       "unknown_field = true\n")};
        expect(static_cast<bool>(invalid));
        if (!invalid) {
            return;
        }
        std::vector<overlay::config_layer> bad_layers{*invalid};
        auto rejected{overlay::config_overlay::build(bad_layers, descriptors)};
        expect(!rejected.has_value());
        if (!rejected) {
            expect(rejected.error().message.find("unknown field") !=
                   std::string::npos);
        }
    };

    "external manifest submod overlay config is readable through the host "
    "config store"_test = [] {
        std::vector<montage::submod_descriptor> submods{
            montage::submod_descriptor{.id = "com.example.ext:alpha",
                                       .mod_id = "com.example.ext",
                                       .config_schema =
                                           std::string{block_pos_schema}},
            montage::submod_descriptor{.id = "com.example.ext:beta",
                                       .mod_id = "com.example.ext"}};
        auto layer{make_layer(overlay::config_layer_kind::user,
                              "[submods.\"com.example.ext:alpha\"]\n"
                              "[submods.\"com.example.ext:alpha\".config]\n"
                              "x = 1\ny = 2\nz = 3\n")};
        expect(static_cast<bool>(layer));
        if (!layer) {
            return;
        }
        std::vector<overlay::config_layer> layers{*layer};
        auto built{overlay::config_overlay::build(layers, submods)};
        expect(static_cast<bool>(built));
        if (!built) {
            return;
        }
        core::config::store store{};
        auto base_document{
            core::config::document::parse_text("name = \"base\"\n")};
        expect(static_cast<bool>(base_document));
        if (!base_document) {
            return;
        }
        expect(store.apply_document("mod/com.example.ext", *base_document)
                   .has_value());
        kernel::service_registry registry{};
        app::composition_scope composed{registry, montage::affinity::current(),
                                        nullptr, &store};
        composed.set_config_overlay(*built);
        mod::loaded_mod external{};
        external.id = "com.example.ext";
        external.version = "1.0.0";
        external.external = true;
        external.submods = submods;
        expect(composed
                   .mount_external_mods(
                       std::span<const mod::loaded_mod>{&external, 1})
                   .has_value());
        expect(composed.activate().has_value());
        auto alpha_view{store.module("mod/com.example.ext/submod/alpha")};
        expect(static_cast<bool>(alpha_view));
        if (alpha_view) {
            expect(alpha_view->valid());
            expect(alpha_view->get_int64("x", 0) == 1);
            expect(alpha_view->get_int64("y", 0) == 2);
            expect(alpha_view->get_int64("z", 0) == 3);
        }
        auto base_view{store.module("mod/com.example.ext")};
        expect(static_cast<bool>(base_view));
        if (base_view) {
            expect(base_view->get_string("name", "") == "base");
        }
        expect(composed.activations().stop("com.example.ext:alpha").ok());
        auto cleared{store.module("mod/com.example.ext/submod/alpha")};
        expect(static_cast<bool>(cleared));
        if (cleared) {
            expect(!cleared->contains("x"));
        }
    };

    "external manifest submod overlay config without a host config store "
    "fails closed"_test = [] {
        std::vector<montage::submod_descriptor> submods{
            montage::submod_descriptor{.id = "com.example.ext:alpha",
                                       .mod_id = "com.example.ext",
                                       .config_schema =
                                           std::string{block_pos_schema}}};
        auto layer{make_layer(overlay::config_layer_kind::user,
                              "[submods.\"com.example.ext:alpha\"]\n"
                              "[submods.\"com.example.ext:alpha\".config]\n"
                              "x = 1\ny = 2\nz = 3\n")};
        expect(static_cast<bool>(layer));
        if (!layer) {
            return;
        }
        std::vector<overlay::config_layer> layers{*layer};
        auto built{overlay::config_overlay::build(layers, submods)};
        expect(static_cast<bool>(built));
        if (!built) {
            return;
        }
        kernel::service_registry registry{};
        app::composition_scope composed{registry};
        composed.set_config_overlay(*built);
        mod::loaded_mod external{};
        external.id = "com.example.ext";
        external.version = "1.0.0";
        external.external = true;
        external.submods = submods;
        expect(composed
                   .mount_external_mods(
                       std::span<const mod::loaded_mod>{&external, 1})
                   .has_value());
        auto activated{composed.activate()};
        expect(!activated.has_value());
        if (!activated) {
            expect(activated.error().code == error_code::unsupported);
        }
        const auto *activation{
            composed.activations().find("com.example.ext:alpha")};
        expect(activation != nullptr);
        if (activation != nullptr) {
            expect(activation->state() == montage::activation_state::pending);
        }
    };

    "external manifest submod apply callback receives the overlay config"_test =
        [] {
            std::string applied{};
            std::vector<montage::submod_descriptor> submods{
                montage::submod_descriptor{
                    .id = "com.example.ext:alpha",
                    .mod_id = "com.example.ext",
                    .config_schema = std::string{block_pos_schema},
                    .apply = [&applied](montage::scope &,
                                        std::string_view config) -> status {
                        applied = std::string{config};
                        return status_ok();
                    }}};
            auto layer{make_layer(overlay::config_layer_kind::user,
                                  "[submods.\"com.example.ext:alpha\"]\n"
                                  "[submods.\"com.example.ext:alpha\".config]\n"
                                  "x = 4\ny = 5\nz = 6\n")};
            expect(static_cast<bool>(layer));
            if (!layer) {
                return;
            }
            std::vector<overlay::config_layer> layers{*layer};
            auto built{overlay::config_overlay::build(layers, submods)};
            expect(static_cast<bool>(built));
            if (!built) {
                return;
            }
            kernel::service_registry registry{};
            app::composition_scope composed{registry};
            composed.set_config_overlay(*built);
            mod::loaded_mod external{};
            external.id = "com.example.ext";
            external.version = "1.0.0";
            external.external = true;
            external.submods = submods;
            expect(composed
                       .mount_external_mods(
                           std::span<const mod::loaded_mod>{&external, 1})
                       .has_value());
            expect(composed.activate().has_value());
            expect(applied.find("x = 4") != std::string::npos) << applied;
            expect(applied.find("y = 5") != std::string::npos) << applied;
            expect(applied.find("z = 6") != std::string::npos) << applied;
        };
};

} // namespace
