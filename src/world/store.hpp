// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
#pragma once

#include <refrain/data/store_lock.hpp>
#include <refrain/world/anvil.hpp>
#include <refrain/world/store.hpp>

namespace refrain::world {

/// Private capability shared only by a single operation and its workers.
/// The sidecar stays outside the tree being swapped and outlives all handles.
struct locked_world {
    std::string root;
    std::shared_ptr<data::store_lock> lock;
    bool read_only;

    static auto acquire(std::string_view path, bool read_only,
                        bool create_parent = false,
                        bool require_directory = false) -> result<locked_world>;
    auto open() const -> result<world_store>;
    auto create() const -> result<world_store>;
    auto recover() const -> result<bool>;
    auto rebuild(const palette_maintenance_options &options) const
        -> result<palette_maintenance_report>;
};

namespace anvil {
auto rebuild_locked(const locked_world &source_world,
                    const locked_world &target_world, bool overwrite,
                    unsigned threads, int zstd_level)
    -> result<palette_gc_result>;
} // namespace anvil

} // namespace refrain::world
