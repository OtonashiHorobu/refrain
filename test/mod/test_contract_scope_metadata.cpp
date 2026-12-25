// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/metadata.hpp>

#include <schema/schema.hpp>

#include <boost/ut.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace boost::ut;
using namespace refrain;

[[nodiscard]] auto find_contract(std::string_view id)
    -> const metadata::contract_entry * {
    for (const auto &entry : metadata::contracts) {
        if (entry.id == id) {
            return &entry;
        }
    }
    return nullptr;
}

[[nodiscard]] auto generate_ridl(std::string_view text)
    -> result<schema::generation> {
    std::vector<schema::source_file> sources{};
    sources.push_back(schema::source_file{
        "idl/refrain/probe.ridl", schema::dialect::ridl, std::string{text}});
    return schema::generate_from_sources(std::move(sources));
}

suite<"mod/contract-scope-metadata"> contract_scope_metadata_tests = [] {
    "generated contracts carry scope and isolatable metadata"_test = [] {
        const auto *world{find_contract("refrain:world")};
        expect(world != nullptr);
        if (world != nullptr) {
            expect(world->scope == "per_world");
            expect(world->isolatable);
        }
        const auto *core{find_contract("refrain:host.core")};
        expect(core != nullptr);
        if (core != nullptr) {
            expect(core->scope == "global");
            expect(!core->isolatable);
        }
        const auto *loader{find_contract("refrain:mod.loader")};
        expect(loader != nullptr);
        if (loader != nullptr) {
            expect(loader->scope == "instanced");
            expect(loader->isolatable);
        }
        const auto *permissions{find_contract("refrain:permissions")};
        expect(permissions != nullptr);
        if (permissions != nullptr) {
            expect(permissions->scope == "global");
            expect(permissions->isolatable);
        }
    };

    "generated metadata maps a schema resource path to its types"_test = [] {
        bool found_intention{false};
        for (const auto &source : metadata::schema_sources) {
            if (source.path !=
                "schema/protocol/777/handshake_serverbound.rsc") {
                continue;
            }
            if (source.type_id ==
                "refrain::protocol::v777::handshake::serverbound::intention") {
                found_intention = true;
            }
        }
        expect(found_intention);
        bool found_type{false};
        for (const auto &type : metadata::types) {
            if (type.id ==
                "refrain::protocol::v777::handshake::serverbound::intention") {
                found_type = true;
                expect(type.kind == 4U);
            }
        }
        expect(found_type);
    };

    "an invalid service scope is rejected by the schema analyzer"_test = [] {
        constexpr std::string_view text{
            R"(module refrain::services::probe;
version 1.0.0;

service probe : 1.0.0 {
    side = server;
    thread = main;
    composition = exclusive;
    scope = every_world;
    provides = [ "refrain:probe" ];
    requires = [ "refrain:core>=1.0.0" ];
    capabilities = [ "probe" ];
    fn ping();
}
)"};
        auto generated{generate_ridl(text)};
        expect(!generated.has_value());
        if (!generated) {
            expect(generated.error().message.find("invalid service scope") !=
                   std::string::npos)
                << generated.error().message;
        }
    };

    "an invalid isolatable value is rejected by the schema parser"_test = [] {
        constexpr std::string_view text{
            R"(module refrain::services::probe;
version 1.0.0;

service probe : 1.0.0 {
    side = server;
    thread = main;
    composition = exclusive;
    isolatable = sometimes;
    provides = [ "refrain:probe" ];
    requires = [ "refrain:core>=1.0.0" ];
    capabilities = [ "probe" ];
    fn ping();
}
)"};
        auto generated{generate_ridl(text)};
        expect(!generated.has_value());
        if (!generated) {
            expect(generated.error().message.find("invalid isolatable value") !=
                   std::string::npos)
                << generated.error().message;
        }
    };
};

} // namespace
