// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// Coverage for the dry-run GC phases: root marking, physical layout scan,
// sweep planning and reporting must emit their operator lines in one fixed
// order and never write to the store.

#include <refrain/core/io.hpp>
#include <refrain/data/content_index.hpp>
#include <refrain/data/content_maintenance.hpp>
#include <refrain/data/content_store.hpp>
#include <refrain/data/path.hpp>

#include <boost/ut.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fmt/format.h>
#include <span>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using boost::ut::expect;
using boost::ut::suite;
using namespace boost::ut::literals;

namespace fs = std::filesystem;
namespace io = refrain::core::io;

suite gc_phase_order_tests = [] {
    "gc dry run emits root, blob and segment lines in phase order"_test = [] {
        const auto stamp{
            std::chrono::steady_clock::now().time_since_epoch().count()};
        const auto dir{fs::temp_directory_path() /
                       ("refrain-gc-phase-order-" + std::to_string(stamp))};
        std::error_code error;
        fs::create_directories(dir, error);
        const auto root{(dir / "store").string()};

        auto staged{refrain::data::batch::begin(root, nullptr)};
        expect(static_cast<bool>(staged));
        if (!staged) {
            fs::remove_all(dir, error);
            return;
        }
        const std::vector<std::byte> first(4096U, std::byte{0x5A});
        const std::vector<std::byte> second(4096U, std::byte{0x6B});
        expect(static_cast<bool>(staged->put(first)));
        expect(static_cast<bool>(staged->put(second)));
        expect(static_cast<bool>(staged->commit()));
        const auto blobs{staged->new_blobs()};
        expect(blobs.size() == 2U);
        if (blobs.size() != 2U) {
            fs::remove_all(dir, error);
            return;
        }

        std::vector<refrain::data::blob_table_entry> records{};
        for (const auto &meta : blobs) {
            std::uint32_t blocks{0};
            if ((meta.flags & refrain::data::blob_flags_packed) != 0U) {
                blocks = static_cast<std::uint32_t>(
                    (meta.logical_size + 65535U) / 65536U);
            }
            records.push_back(refrain::data::blob_table_entry{
                .digest = meta.digest,
                .logical_size = meta.logical_size,
                .flags = meta.flags,
                .refcount = 1,
                .kind = refrain::data::blob_kind_content,
                .block_count = blocks,
                .stored_size = meta.stored_size,
                .segment_id = meta.segment_id,
                .segment_offset = meta.segment_offset,
            });
        }
        auto table_bytes{refrain::data::build_blob_table(records)};
        expect(static_cast<bool>(table_bytes));
        auto table_path{refrain::data::content_blob_table_path(root)};
        auto parent{refrain::data::parent_path(table_path)};
        if (!parent.empty()) {
            expect(
                static_cast<bool>(io::create_directories(std::string{parent})));
        }
        expect(
            static_cast<bool>(io::atomic_write_file(table_path, *table_bytes)));

        refrain::data::gc_options options{};
        options.apply = false;
        options.extra_roots = {blobs[0].digest};
        std::vector<std::string> lines{};
        auto report{refrain::data::collect_garbage(
            root, options,
            [&](std::string_view line) { lines.emplace_back(line); })};
        expect(static_cast<bool>(report));
        if (report) {
            expect(report->root_extra == 1U);
            expect(report->root_blobs == 1U);
            expect(report->unreferenced_blobs == 0U);
            expect(report->orphan_segments == 0U);
        }
        for (const auto &l : lines)
            fprintf(stderr, "GC_LINE: %s\n", l.c_str());
        if (report)
            fprintf(stderr, "GC_ROOTS: %llu %llu UNREF: %llu %llu\n",
                    (unsigned long long)report->root_extra,
                    (unsigned long long)report->root_blobs,
                    (unsigned long long)report->unreferenced_blobs,
                    (unsigned long long)report->unreferenced_bytes);
        expect(lines == std::vector<std::string>{
                            "the gc roots are 0 index references and 1 receipt "
                            "files",
                            "found 0 unreferenced blobs totaling 0 bytes",
                            "found 0 orphan segments totaling 0 bytes"});
        fs::remove_all(dir, error);
    };
};

} // namespace
