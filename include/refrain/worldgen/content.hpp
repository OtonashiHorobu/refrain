// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// Materialisation of the worldgen datapack snapshot. The snapshot is generated
// locally from the user's server jar and is not committed; the existing
// filesystem loaders consume the extracted tree.

#pragma once

#include <refrain/core/error.hpp>

#include <string>
#include <string_view>

namespace refrain::worldgen {

/// Returns a directory that contains the `<namespace>/worldgen` and
/// `<namespace>/tags` trees. A directory is returned unchanged; a missing one
/// fails with the command that generates the snapshot. A `.zip` archive is
/// cached beside the archive under an owner-private `.refrain-worldgen`
/// directory keyed by the full archive digest. Published paths stay valid
/// until offline cleanup. The archive parent must be trusted and writable.
/// Concurrent callers may run: publication for one digest serializes on a
/// lock in that digest's store, while different digests and data directories
/// do not block one another. A failed publication removes its staging tree;
/// sixteen unusable generations for one digest fail with limit_exceeded and
/// name the store to remove offline.
[[nodiscard]] auto materialize_worldgen_data(std::string_view path)
    -> result<std::string>;

} // namespace refrain::worldgen
