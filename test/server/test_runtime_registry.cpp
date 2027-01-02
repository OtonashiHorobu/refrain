// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// Runtime startup validates the entity type registry before serving.

#include <refrain/server/server_runtime.hpp>
#include <refrain/server/world_port.hpp>
#include <refrain/world/create.hpp>

#include <boost/ut.hpp>

#include <filesystem>
#include <fstream>
#include <string>

#include "support/direct_world_handles.hpp"
#include "support/light_tables.hpp"
#include "support/scratch_directory.hpp"

namespace {

using boost::ut::expect;
using boost::ut::suite;
using namespace boost::ut::literals;
using boost::ut::operators::operator/;

namespace server = refrain::server;
namespace world = refrain::world;
namespace test_support = refrain::test_support;
using refrain::test::direct_handles;

const suite runtime_registry_tests = [] {
    boost::ut::tag("slow") /
        "runtime registry/run_server rejects tables without the entity type "
        "registry"_test = [] {
        const test_support::scratch_directory directory{};
        const auto world_path{directory.path() / "world"};
        const auto tables_path{directory.path() / "tables.rvtb"};
        expect(static_cast<bool>(
            world::create_world(world_path.string(), 17, "world")));
        const auto tables{test_support::light_tables_bytes(false)};
        {
            std::ofstream out{tables_path, std::ios::binary};
            out.write(reinterpret_cast<const char *>(tables.data()),
                      static_cast<std::streamsize>(tables.size()));
            expect(static_cast<bool>(out));
        }
        direct_handles handles{};
        auto port{server::make_world_port(handles.handles)};
        expect(port != nullptr);
        if (!port) {
            return;
        }
        server::server_run_options options{};
        options.world_path = world_path.string();
        options.tables_path = tables_path.string();
        options.ticks = 1;
        expect(server::run_server(options, handles.handles, *port) != 0);
        port->close();
    };

    boost::ut::tag("slow") /
        "runtime registry/run_server rejects an unavailable tables file"_test =
        [] {
            const test_support::scratch_directory directory{};
            const auto world_path{directory.path() / "world"};
            expect(static_cast<bool>(
                world::create_world(world_path.string(), 17, "world")));
            direct_handles handles{};
            auto port{server::make_world_port(handles.handles)};
            expect(port != nullptr);
            if (!port) {
                return;
            }
            server::server_run_options options{};
            options.world_path = world_path.string();
            options.tables_path = (directory.path() / "missing.rvtb").string();
            options.ticks = 1;
            expect(server::run_server(options, handles.handles, *port) != 0);
            port->close();
        };
};

} // namespace
