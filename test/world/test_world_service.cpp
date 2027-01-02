// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/app/world_service.hpp>
#include <refrain/world/store.hpp>

#include "support/scratch_directory.hpp"

#include <boost/ut.hpp>

#include <array>
#include <cstddef>
#include <string>

namespace {

using namespace boost::ut;
namespace world = refrain::world;

} // namespace

suite world_service = [] {
    "world compact takes the exclusive writer lock"_test = [] {
        const refrain::test_support::scratch_directory scratch;
        const auto root{(scratch.path() / "world").string()};
        {
            auto store{world::world_store::create(root)};
            expect(store.has_value());
            if (!store) {
                return;
            }
            const std::array<std::byte, 3> payload{std::byte{1}, std::byte{2},
                                                   std::byte{3}};
            expect(static_cast<bool>(store->objects().write(
                "test/object.bin", payload, world::object_media::binary)));
            expect(static_cast<bool>(
                store->blobs().write("test", "blob", payload)));
            expect(static_cast<bool>(store->commit()));
        }

        refrain::app::world_compact_options options{};
        options.path = root;
        expect(refrain::app::run_world_compact(options) == 0);

        {
            auto writer{world::world_store::open(root)};
            expect(writer.has_value());
            if (!writer) {
                return;
            }
            expect(refrain::app::run_world_compact(options) == 1);
        }
        {
            auto reader{world::world_store::open_read_only(root)};
            expect(reader.has_value());
            if (!reader) {
                return;
            }
            expect(refrain::app::run_world_compact(options) == 1);
        }
        expect(refrain::app::run_world_compact(options) == 0);
    };
};
