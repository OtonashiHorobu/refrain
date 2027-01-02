// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/server/entity_type_table.hpp>

#include <refrain/data/resource_location.hpp>
#include <refrain/data/vanilla.hpp>

#include <cstdint>
#include <limits>
#include <string_view>

namespace refrain::server {
namespace {

auto insert_entry(std::map<std::string, std::uint32_t, std::less<>> &by_name,
                  std::map<std::uint32_t, std::string> &by_id, std::string name,
                  std::int32_t protocol_id) -> status {
    if (protocol_id < 0) {
        return std::unexpected{make_error(error_code::invalid_argument,
                                          "entity type '" + name +
                                              "' has a negative protocol id")};
    }
    const auto id{static_cast<std::uint32_t>(protocol_id)};
    if (by_name.contains(name)) {
        return std::unexpected{make_error(error_code::invalid_argument,
                                          "entity type '" + name +
                                              "' is declared more than once")};
    }
    if (by_id.contains(id)) {
        return std::unexpected{make_error(
            error_code::invalid_argument,
            "entity type protocol id " + std::to_string(id) +
                " is already assigned to '" + by_id.find(id)->second + "'")};
    }
    by_name.emplace(name, id);
    by_id.emplace(id, std::move(name));
    return status_ok();
}

} // namespace

auto entity_type_id(const data::vanilla_tables *tables, std::string_view name)
    -> std::optional<std::uint32_t> {
    if (tables == nullptr) {
        return std::nullopt;
    }
    const auto registry{tables->find_registry("minecraft:entity_type")};
    if (!registry.has_value()) {
        return std::nullopt;
    }
    const auto count{tables->registry_entry_count(*registry)};
    for (std::uint32_t index{0}; index < count; ++index) {
        const auto entry{tables->registry_entry(*registry, index)};
        if (entry.name == name) {
            return entry.protocol_id < 0
                       ? std::nullopt
                       : std::optional<std::uint32_t>{
                             static_cast<std::uint32_t>(entry.protocol_id)};
        }
    }
    return std::nullopt;
}

auto entity_type_table::build(
    const data::vanilla_tables &tables,
    std::span<const entity_type_contribution> contributions)
    -> result<entity_type_table> {
    const auto registry{tables.find_registry("minecraft:entity_type")};
    if (!registry.has_value()) {
        return std::unexpected{make_error(
            error_code::not_found,
            "vanilla tables do not contain the entity type registry")};
    }
    entity_type_table table{};
    const auto count{tables.registry_entry_count(*registry)};
    for (std::uint32_t index{0}; index < count; ++index) {
        const auto entry{tables.registry_entry(*registry, index)};
        const auto parsed{data::resource_location::parse(entry.name)};
        if (!parsed) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                "vanilla entity type name '" + std::string{entry.name} +
                    "' is not a resource location")};
        }
        if (auto inserted{insert_entry(table.by_name_, table.by_id_,
                                       parsed->to_string(), entry.protocol_id)};
            !inserted) {
            return std::unexpected{std::move(inserted.error())};
        }
    }
    for (const auto &contribution : contributions) {
        const auto parsed{data::resource_location::parse(contribution.name)};
        if (!parsed) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                "entity type contribution name '" + contribution.name +
                    "' is not a resource location")};
        }
        if (contribution.protocol_id >
            static_cast<std::uint32_t>(
                std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected{
                make_error(error_code::invalid_argument,
                           "entity type contribution '" + parsed->to_string() +
                               "' protocol id is out of range")};
        }
        if (auto inserted{insert_entry(
                table.by_name_, table.by_id_, parsed->to_string(),
                static_cast<std::int32_t>(contribution.protocol_id))};
            !inserted) {
            return std::unexpected{std::move(inserted.error())};
        }
    }
    if (!table.by_name_.contains("minecraft:player")) {
        return std::unexpected{make_error(
            error_code::not_found,
            "entity type registry does not contain minecraft:player")};
    }
    return table;
}

auto entity_type_table::find(std::string_view name) const noexcept
    -> std::optional<std::uint32_t> {
    const auto found{by_name_.find(name)};
    if (found == by_name_.end()) {
        return std::nullopt;
    }
    return found->second;
}

auto entity_type_table::name(std::uint32_t protocol_id) const noexcept
    -> std::optional<std::string_view> {
    const auto found{by_id_.find(protocol_id)};
    if (found == by_id_.end()) {
        return std::nullopt;
    }
    return found->second;
}

auto entity_type_table::size() const noexcept -> std::size_t {
    return by_name_.size();
}

} // namespace refrain::server
