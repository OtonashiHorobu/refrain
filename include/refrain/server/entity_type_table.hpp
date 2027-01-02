// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// Entity type ids are protocol constants built into the client. The vanilla
// table supplies the built-in registry; runtime providers may append additional
// entity types before the table is frozen for a server run.

#pragma once

#include <refrain/error.hpp>
#include <refrain/mod/handoff/entity_type_contribution.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace refrain::data {
class vanilla_tables;
} // namespace refrain::data

namespace refrain::server {

/// Look up one entity type id in the vanilla table without building a full
/// table. Returns nothing when the table pointer is null or has no matching
/// entry.
[[nodiscard]] auto entity_type_id(const data::vanilla_tables *tables,
                                  std::string_view name)
    -> std::optional<std::uint32_t>;

/// Immutable bidirectional lookup between entity type names and numeric ids.
/// Construction validates every name and rejects duplicate names or ids so the
/// projection never guesses a type id at packet-emission time.
class entity_type_table {
  public:
    /// Build the lookup from the tracked registry plus runtime contributions.
    /// Every name is canonicalized and validated, so callers may pass the same
    /// spelling they use in entity state; the registry must contain the player
    /// type because player broadcasts resolve it from this table.
    [[nodiscard]] static auto
    build(const data::vanilla_tables &tables,
          std::span<const entity_type_contribution> contributions = {})
        -> result<entity_type_table>;

    [[nodiscard]] auto find(std::string_view name) const noexcept
        -> std::optional<std::uint32_t>;
    [[nodiscard]] auto name(std::uint32_t protocol_id) const noexcept
        -> std::optional<std::string_view>;
    [[nodiscard]] auto size() const noexcept -> std::size_t;

  private:
    std::map<std::string, std::uint32_t, std::less<>> by_name_{};
    std::map<std::uint32_t, std::string> by_id_{};
};

} // namespace refrain::server
