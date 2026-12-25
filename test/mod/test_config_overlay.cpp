// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/app/composition_scope.hpp>
#include <refrain/mod/config_overlay.hpp>
#include <refrain/mod/host.hpp>
#include <refrain/mod/static_mod.hpp>

#include <boost/ut.hpp>
#include <fmt/format.h>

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
                                        "x = 9\n")};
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
                // y and z entries are gone instead of being deep-merged.
                expect(config->find("y") == std::string_view::npos);
                expect(config->find("z") == std::string_view::npos);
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
                           "x = 5\n"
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
                           "[submods.\"com.example.pos\".config]\nx = 1\n")};
            const auto server{
                make_layer(overlay::config_layer_kind::server,
                           "[submods.\"com.example.pos\"]\n"
                           "[submods.\"com.example.pos\".config]\nx = 2\n")};
            const auto world{
                make_layer(overlay::config_layer_kind::world,
                           "[submods.\"com.example.pos\"]\n"
                           "[submods.\"com.example.pos\".config]\nx = 3\n")};
            const auto user{
                make_layer(overlay::config_layer_kind::user,
                           "[submods.\"com.example.pos\"]\n"
                           "[submods.\"com.example.pos\".config]\nx = 4\n")};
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
                       "[submods.\"com.example.pos\".config]\nx = 1\n")};
        auto from_user{build_with(overlay::config_layer_kind::user,
                                  "[submods.\"com.example.pos\"]\n"
                                  "[submods.\"com.example.pos\".config]\n"
                                  "x = 1\n")};
        auto changed{build_with(overlay::config_layer_kind::user,
                                "[submods.\"com.example.pos\"]\n"
                                "[submods.\"com.example.pos\".config]\n"
                                "x = 2\n")};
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
};

} // namespace
