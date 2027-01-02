// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// Contract implementation of `server::world_port` over the generated
// `refrain:world`, `refrain:sim` and `refrain:storage` ABIs. Kept in its own
// translation unit so the direct path and the selection rule stay small.

#include <refrain/server/world_port.hpp>

#include <refrain/contracts/abi.hpp>
#include <refrain/contracts/services/sim.hpp>
#include <refrain/contracts/services/storage.hpp>
#include <refrain/contracts/services/world.hpp>
#include <refrain/core/error.hpp>
#include <refrain/core/log.hpp>
#include <refrain/server/world_bootstrap.hpp>
#include <refrain/world/chunk_codec.hpp>

#include <fmt/format.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "world_port_impl.hpp"

namespace {

[[nodiscard]] auto contract_error(std::string_view operation,
                                  std::string_view reason) -> refrain::error {
    return refrain::make_error(
        refrain::error_code::unsupported,
        fmt::format("contract world port cannot serve {}: {}", operation,
                    reason));
}

[[nodiscard]] auto contract_status(std::string_view operation,
                                   std::string_view reason) -> refrain::status {
    return std::unexpected{contract_error(operation, reason)};
}

/// A `refrain:world` error code -> the runtime error. The provider's code is
/// kept in the message so an operator sees which operation and failure class.
[[nodiscard]] auto world_failure(std::string_view call, std::uint32_t code)
    -> refrain::error {
    using world_error = refrain::services::world::world_error;
    auto mapped{refrain::error_code::io_error};
    switch (static_cast<world_error>(code)) {
    case world_error::chunk_not_loaded:
        mapped = refrain::error_code::not_found;
        break;
    case world_error::out_of_bounds:
        mapped = refrain::error_code::invalid_argument;
        break;
    case world_error::not_implemented:
        mapped = refrain::error_code::unsupported;
        break;
    case world_error::already_open:
    case world_error::already_exists:
        mapped = refrain::error_code::already_exists;
        break;
    default:
        break;
    }
    return refrain::make_error(
        mapped, fmt::format("refrain:world {} failed ({})", call, code));
}

/// A provider that answers an optional call with an error is reporting a real
/// failure: the empty slot is how a provider declares a setting does not
/// apply, so an error status from a filled slot is never a skip.
[[nodiscard]] auto provider_failure(std::string_view call, std::uint32_t code)
    -> refrain::status {
    return std::unexpected{world_failure(call, code)};
}

/// `refrain:sim` error -> the runtime error. A missing record or handle is a
/// value the caller distinguishes; every other code is a provider failure. The
/// call name stays in the message so an operator sees which operation failed.
[[nodiscard]] auto sim_failure(std::string_view call, std::uint32_t code)
    -> refrain::error {
    using sim_error = refrain::services::sim::sim_error;
    auto mapped{refrain::error_code::io_error};
    switch (static_cast<sim_error>(code)) {
    case sim_error::not_found:
        mapped = refrain::error_code::not_found;
        break;
    case sim_error::already_open:
        mapped = refrain::error_code::already_exists;
        break;
    case sim_error::invalid_argument:
    case sim_error::out_of_bounds:
        mapped = refrain::error_code::invalid_argument;
        break;
    default:
        break;
    }
    return refrain::make_error(
        mapped, fmt::format("refrain:sim {} failed ({})", call, code));
}

/// The player calls are appended slots. A provider that leaves one empty
/// declares that it does not serve the player table; the port names the
/// operation instead of calling through a null function pointer or returning
/// an empty table.
[[nodiscard]] auto player_gap(std::string_view operation) -> refrain::error {
    return contract_error(operation,
                          "the provider does not implement the player calls");
}

/// A provider table shorter than the layout the runtime calls through cannot
/// be used: the generated wrapper reads slots past its end. Report the
/// service and both sizes instead of running a stale table.
[[nodiscard]] auto vtable_size_error(std::string_view service,
                                     std::uint32_t declared,
                                     std::uint32_t required)
    -> std::optional<refrain::error> {
    if (declared >= required) {
        return std::nullopt;
    }
    return refrain::make_error(
        refrain::error_code::version_mismatch,
        fmt::format("{} provider vtable is {} bytes, the runtime needs the "
                    "{} byte layout",
                    service, declared, required));
}

constexpr refrain::log::logger log_world{"world"};

} // namespace

namespace refrain::server {

namespace abi = refrain::contracts;

namespace {

/// Copy the borrowed provider view into the runtime's player projection. The
/// provider keeps the backing storage alive for the duration of the call, so
/// the strings and the profile uuid are copied here.
[[nodiscard]] auto project_player(const services::sim::player_info &info)
    -> player_projection {
    player_projection projected{};
    projected.connection = info.connection;
    const auto profile{abi::as_bytes(info.profile_id)};
    const auto copied{
        std::min<std::size_t>(profile.size(), projected.profile_id.size())};
    std::copy_n(profile.begin(), copied, projected.profile_id.begin());
    projected.name = std::string{abi::as_string_view(info.name)};
    projected.world = std::string{abi::as_string_view(info.world)};
    projected.entity_id = info.entity_id;
    projected.x = info.x;
    projected.y = info.y;
    projected.z = info.z;
    projected.yaw = info.yaw;
    projected.pitch = info.pitch;
    projected.on_ground = info.on_ground != 0;
    projected.game_mode = info.game_mode;
    projected.health = info.health;
    projected.view_distance = info.view_distance;
    projected.client_driven = info.client_driven != 0;
    projected.dead = info.dead != 0;
    projected.food_level = info.food_level;
    projected.saturation = info.saturation;
    projected.experience_progress = info.experience_progress;
    projected.experience_level = info.experience_level;
    projected.total_experience = info.total_experience;
    projected.last_attacker = info.last_attacker;
    projected.last_damage = info.last_damage;
    projected.selected_slot = info.selected_slot;
    return projected;
}

/// Convert one runtime registration into the contract struct. The strings and
/// the profile bytes are borrowed from `record` for the duration of the call.
[[nodiscard]] auto
make_player_registration(const sim::player_table::registration &record)
    -> services::sim::player_registration {
    auto value{services::sim::make_player_registration()};
    value.connection = record.connection;
    value.profile_id = abi::to_borrowed(std::span<const std::uint8_t>{
        record.profile_id.data(), record.profile_id.size()});
    value.name = abi::to_borrowed(record.name);
    value.world = abi::to_borrowed(record.world);
    value.x = record.x;
    value.y = record.y;
    value.z = record.z;
    value.game_mode = record.game_mode;
    value.inventory_slots = record.inventory_slots;
    value.client_driven = record.client_driven ? 1 : 0;
    return value;
}

[[nodiscard]] auto to_core_chunk_pos(const sim::chunk_pos &pos)
    -> core::chunk_pos {
    auto value{core::make_chunk_pos()};
    value.x = pos.x;
    value.z = pos.z;
    return value;
}

[[nodiscard]] auto to_core_block_pos(const sim::block_pos &pos)
    -> core::block_pos {
    auto value{core::make_block_pos()};
    value.x = pos.x;
    value.y = pos.y;
    value.z = pos.z;
    return value;
}

[[nodiscard]] auto
decode_inventory_item(const services::sim::inventory_item &entry)
    -> refrain::result<sim::item_stack> {
    if ((entry.enchantments.data == nullptr && entry.enchantments.len != 0)) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::invalid_argument,
            "refrain:sim inventory projection carries an invalid "
            "enchantment slice")};
    }
    sim::item_stack stack{
        .item = std::string{abi::as_string_view(entry.item)},
        .count = entry.count,
    };
    if (entry.damage != 0) {
        sim::set_stack_damage(stack, entry.damage);
    }
    const auto custom{abi::as_string_view(entry.custom_name)};
    if (!custom.empty()) {
        sim::set_stack_custom_name(stack, std::string{custom});
    }
    if (entry.enchantments.len != 0) {
        std::vector<sim::item_enchantment> enchantments{};
        enchantments.reserve(static_cast<std::size_t>(entry.enchantments.len));
        for (std::uint64_t index{0}; index < entry.enchantments.len; ++index) {
            const auto &element{entry.enchantments.data[index]};
            if (element.struct_size !=
                REFRAIN_SERVICES_SIM_INVENTORY_ENCHANTMENT_SIZE) {
                return std::unexpected{refrain::make_error(
                    refrain::error_code::invalid_argument,
                    "refrain:sim inventory enchantment has an unexpected "
                    "layout size")};
            }
            enchantments.push_back(sim::item_enchantment{
                .enchantment = std::string{abi::as_string_view(element.name)},
                .level = element.level,
            });
        }
        if (auto applied{
                sim::set_stack_enchantments(stack, std::move(enchantments))};
            !applied) {
            return std::unexpected{std::move(applied.error())};
        }
    }
    return stack;
}

/// The contract path: every operation is an ABI call on the active
/// `refrain:world`, `refrain:sim` and `refrain:storage` providers.
///
/// The port opens `refrain:storage` once and hands the resulting handle to the
/// world and sim providers, so one store serves the whole composition however
/// it is composed: a provider never opens the level directory itself, and
/// mixing a replacement with a first-party provider no longer double-opens.
class contract_world_port final : public world_port {
  public:
    explicit contract_world_port(server_service_handles handles)
        : handles_{std::move(handles)} {}

    ~contract_world_port() override { close(); }

    auto open(std::string_view path) -> status override {
        if (handles_.world == nullptr || handles_.sim == nullptr ||
            handles_.storage == nullptr) {
            return std::unexpected{make_error(
                error_code::not_found, "the composition has no active world, "
                                       "sim or storage provider")};
        }
        // The generated wrapper reads slots past the header without checking
        // the table length, so a provider built against an older layout is
        // rejected here by its declared size instead of running a stale table.
        if (const auto error{
                vtable_size_error("refrain:world", handles_.world->struct_size,
                                  REFRAIN_SERVICES_WORLD_VTABLE_SIZE)};
            error.has_value()) {
            return std::unexpected{*error};
        }
        if (const auto error{
                vtable_size_error("refrain:sim", handles_.sim->struct_size,
                                  REFRAIN_SERVICES_SIM_VTABLE_SIZE)};
            error.has_value()) {
            return std::unexpected{*error};
        }
        if (const auto error{vtable_size_error(
                "refrain:storage", handles_.storage->struct_size,
                REFRAIN_SERVICES_STORAGE_VTABLE_SIZE)};
            error.has_value()) {
            return std::unexpected{*error};
        }
        if (opened_) {
            return std::unexpected{
                make_error(error_code::already_exists,
                           "contract world port already open")};
        }
        item_table_ = {};
        item_rules_available_ = false;
        // One store, opened once: the world and sim providers receive the
        // handle instead of opening the directory themselves.
        auto storage{storage_provider().open_world(make_storage_config(path))};
        if (!storage) {
            if (static_cast<refrain_status>(storage.error()) ==
                REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_ALREADY_OPEN) {
                return std::unexpected{
                    make_error(error_code::already_exists,
                               fmt::format("world '{}' is already open or "
                                           "locked by another process",
                                           path))};
            }
            return std::unexpected{make_error(
                error_code::io_error,
                fmt::format("refrain:storage open_world failed ({})",
                            static_cast<std::uint32_t>(storage.error())))};
        }
        storage_world_ = core::storage_world{storage->world};
        auto sim{sim_provider().open_world(make_sim_config(*storage))};
        if (!sim) {
            static_cast<void>(storage_provider().close_world(storage_world_));
            storage_world_ = {};
            return std::unexpected{make_error(
                error_code::io_error,
                fmt::format("refrain:sim open_world failed ({})",
                            static_cast<std::uint32_t>(sim.error())))};
        }
        sim_world_ = *sim;
        // The aggregate is handed down through the contract: the simulation
        // provider owns the world object, the world provider borrows it. With
        // no aggregate named, the world provider opens its own state, and the
        // two stay independent views of one store.
        const auto aggregate{borrow_sim_aggregate()};
        if (auto opened{world_provider().open_world(
                make_world_config(*storage, aggregate))};
            !opened) {
            static_cast<void>(sim_provider().close_world(sim_world_));
            sim_world_ = {};
            static_cast<void>(storage_provider().close_world(storage_world_));
            storage_world_ = {};
            return std::unexpected{make_error(
                error_code::io_error,
                fmt::format("refrain:world open_world failed ({})",
                            static_cast<std::uint32_t>(opened.error())))};
        }
        world_open_ = true;
        opened_ = true;
        item_rules_available_ =
            world_provider().table().set_item_table != nullptr ||
            sim_provider().table().set_item_table != nullptr;
        event_bus_.clear();
        event_listener_available_ = false;
        if (sim_provider().table().set_event_listener != nullptr) {
            auto registered{sim_provider().set_event_listener(
                sim_world_, &contract_world_port::on_sim_event, this)};
            if (registered) {
                event_listener_available_ = true;
            } else {
                log_world.debug(
                    "failed to register the sim event listener: {}",
                    sim_failure("set_event_listener",
                                static_cast<std::uint32_t>(registered.error()))
                        .message);
            }
        }
        return status_ok();
    }

    void close() noexcept override {
        if (!opened_) {
            return;
        }
        opened_ = false;
        detach_event_listener();
        // The providers hold views over the storage handle, so they close
        // before the store they were given does.
        if (world_open_) {
            static_cast<void>(world_provider().close_world());
            world_open_ = false;
        }
        if (sim_world_ != services::sim::sim_world{}) {
            static_cast<void>(sim_provider().close_world(sim_world_));
            sim_world_ = {};
        }
        if (storage_world_ != core::storage_world{}) {
            static_cast<void>(storage_provider().close_world(storage_world_));
            storage_world_ = {};
        }
        chunk_cache_.clear();
    }

    /// Clear the provider's event listener while the sim world is still open;
    /// the callback borrows this port and must not outlive it.
    void detach_event_listener() noexcept {
        if (sim_world_ != services::sim::sim_world{} &&
            sim_provider().table().set_event_listener != nullptr) {
            static_cast<void>(sim_provider().set_event_listener(
                sim_world_, nullptr, nullptr));
        }
        event_listener_available_ = false;
        event_bus_.clear();
    }

    auto level() -> result<world::level_projection> override {
        if (!world_open_) {
            return std::unexpected{
                contract_error("level", "the world is not open")};
        }
        if (world_provider().table().level == nullptr) {
            // A table with the current length may still leave an optional slot
            // empty; name the gap instead of calling through null.
            return std::unexpected{contract_error(
                "level", "the provider does not implement the level "
                         "projection")};
        }
        auto projected{world_provider().level()};
        if (!projected) {
            if (projected.error() ==
                services::world::world_error::not_implemented) {
                return std::unexpected{contract_error(
                    "level", "the provider does not implement the level "
                             "projection")};
            }
            return std::unexpected{make_error(
                error_code::io_error,
                fmt::format("refrain:world level failed ({})",
                            static_cast<std::uint32_t>(projected.error())))};
        }
        world::level_info record{};
        record.data_version = projected->level.data_version;
        record.seed = projected->level.seed;
        record.spawn_x = projected->level.spawn_x;
        record.spawn_y = projected->level.spawn_y;
        record.spawn_z = projected->level.spawn_z;
        record.time = projected->level.time;
        // The ABI string is borrowed for the duration of the call, so own it
        // before the provider can reuse its buffer.
        record.level_name =
            std::string{abi::as_string_view(projected->level.level_name)};
        record.game_mode = projected->level.game_mode;
        record.hardcore = projected->level.hardcore != 0;
        record.difficulty = projected->level.difficulty;
        record.difficulty_locked = projected->level.difficulty_locked != 0;
        return world::level_projection{.level = std::move(record),
                                       .has_chunks =
                                           projected->has_chunks != 0};
    }

    auto loaded_chunks() const noexcept -> std::size_t override {
        if (!world_open_ || world_provider().table().loaded_chunks == nullptr) {
            return 0;
        }
        return static_cast<std::size_t>(world_provider().loaded_chunks());
    }

    auto column_loaded(const sim::chunk_pos &pos) const noexcept
        -> bool override {
        if (!world_open_ || world_provider().table().column_loaded == nullptr) {
            // A port that cannot ask its provider leaves the unloaded-column
            // decision to the provider's block read instead of guessing.
            return true;
        }
        return world_provider().column_loaded(to_core_chunk_pos(pos)) != 0;
    }

    auto set_zstd_level(int level) -> status override {
        if (!world_open_) {
            return contract_status("set_zstd_level", "the world is not open");
        }
        if (world_provider().table().set_zstd_level == nullptr) {
            // An empty slot means the provider does not apply compression
            // settings: nothing to configure, and the requested level does not
            // take effect. Report that once so an operator who pinned a level
            // learns the provider ignored it.
            if (!zstd_level_skip_reported_) {
                log_world.warn("the provider applies its own compression "
                               "policy, so zstd level {} is not applied",
                               level);
                zstd_level_skip_reported_ = true;
            }
            return status_ok();
        }
        auto configured{world_provider().set_zstd_level(level)};
        if (!configured) {
            return provider_failure(
                "set_zstd_level",
                static_cast<std::uint32_t>(configured.error()));
        }
        return status_ok();
    }

    auto set_zstd_policy(const sim::zstd_policy &policy) -> status override {
        if (!world_open_) {
            return contract_status("set_zstd_policy", "the world is not open");
        }
        if (world_provider().table().set_zstd_policy == nullptr) {
            if (!zstd_policy_skip_reported_) {
                log_world.warn("the provider applies its own compression "
                               "policy, so the zstd policy is not applied");
                zstd_policy_skip_reported_ = true;
            }
            return status_ok();
        }
        auto abi_policy{services::world::make_zstd_policy()};
        abi_policy.near_level = policy.near_level;
        abi_policy.mid_level = policy.mid_level;
        abi_policy.far_level = policy.far_level;
        abi_policy.near_radius = policy.near_radius;
        abi_policy.mid_radius = policy.mid_radius;
        auto configured{world_provider().set_zstd_policy(abi_policy)};
        if (!configured) {
            return provider_failure(
                "set_zstd_policy",
                static_cast<std::uint32_t>(configured.error()));
        }
        return status_ok();
    }

    auto zstd_level() const noexcept -> std::optional<int> override {
        if (!world_open_ || world_provider().table().zstd_level == nullptr) {
            // A provider that does not apply compression settings has no
            // effective level to report; absence of the setting is not a
            // failure.
            return std::nullopt;
        }
        return static_cast<int>(world_provider().zstd_level());
    }

    void seed(std::uint64_t value) noexcept override {
        if (world_open_ && world_provider().table().seed != nullptr) {
            world_provider().seed(value);
        }
        if (sim_world_ != services::sim::sim_world{} &&
            sim_provider().table().seed != nullptr) {
            sim_provider().seed(sim_world_, value);
        }
    }

    void set_item_table(sim::item_table table) override {
        if (!world_open_) {
            return;
        }
        item_table_ = std::move(table);
        const bool apply_world_rules{world_provider().table().set_item_table !=
                                     nullptr};
        const bool apply_sim_rules{sim_provider().table().set_item_table !=
                                       nullptr &&
                                   sim_world_ != services::sim::sim_world{}};
        if (!apply_world_rules && !apply_sim_rules) {
            if (!item_table_skip_reported_) {
                log_world.warn(
                    "the active providers own their item model, so the "
                    "runtime item table is not applied");
                item_table_skip_reported_ = true;
            }
            item_rules_available_ = false;
            return;
        }
        std::vector<services::world::item_rule> rules{};
        rules.reserve(item_table_.size());
        std::vector<services::sim::item_rule> sim_rule_entries{};
        if (apply_sim_rules) {
            sim_rule_entries.reserve(item_table_.size());
        }
        for (const auto &[name, definition] : item_table_.entries()) {
            auto rule{services::world::make_item_rule()};
            rule.name = abi::to_borrowed(name);
            rule.max_stack_size = definition.max_stack_size;
            rule.max_damage = definition.max_damage;
            rules.push_back(rule);
            if (apply_sim_rules) {
                auto sim_rule{services::sim::make_item_rule()};
                sim_rule.name = abi::to_borrowed(name);
                sim_rule.max_stack_size = definition.max_stack_size;
                sim_rule.max_damage = definition.max_damage;
                sim_rule_entries.push_back(sim_rule);
            }
        }
        bool accepted{false};
        if (apply_world_rules) {
            auto applied{world_provider().set_item_table(rules)};
            if (!applied) {
                log_world.warn(
                    "failed to pass the item table to the world "
                    "provider: {}",
                    world_failure("set_item_table",
                                  static_cast<std::uint32_t>(applied.error()))
                        .message);
            } else {
                accepted = true;
            }
        }
        if (apply_sim_rules) {
            auto applied{
                sim_provider().set_item_table(sim_world_, sim_rule_entries)};
            if (!applied) {
                log_world.warn(
                    "failed to pass the item table to the sim provider: {}",
                    sim_failure("set_item_table",
                                static_cast<std::uint32_t>(applied.error()))
                        .message);
            } else {
                accepted = true;
            }
        }
        item_rules_available_ = accepted;
    }

    auto set_block_light_table(sim::block_light_table table)
        -> status override {
        if (!world_open_) {
            return contract_status("set_block_light_table",
                                   "the world is not open");
        }
        const bool world_slot{world_provider().table().set_block_light_table !=
                              nullptr};
        const bool sim_slot{sim_world_ != services::sim::sim_world{} &&
                            sim_provider().table().set_block_light_table !=
                                nullptr};
        if (!world_slot && !sim_slot) {
            return contract_status("set_block_light_table",
                                   "no provider implements block light rules");
        }
        auto payload{table.serialize()};
        if (payload.empty() && !table.empty()) {
            return std::unexpected{
                make_error(error_code::invalid_argument,
                           "failed to serialize the block light table")};
        }
        const auto bytes{std::span<const std::uint8_t>{
            reinterpret_cast<const std::uint8_t *>(payload.data()),
            payload.size()}};
        if (world_slot) {
            auto applied{world_provider().set_block_light_table(bytes)};
            if (!applied) {
                return std::unexpected{
                    world_failure("set_block_light_table",
                                  static_cast<std::uint32_t>(applied.error()))};
            }
        }
        if (sim_slot) {
            auto applied{
                sim_provider().set_block_light_table(sim_world_, bytes)};
            if (!applied) {
                return std::unexpected{
                    sim_failure("set_block_light_table",
                                static_cast<std::uint32_t>(applied.error()))};
            }
        }
        return status_ok();
    }

    auto players() noexcept -> sim::player_table * override { return nullptr; }

    auto registry() noexcept -> sim::block_registry * override {
        return nullptr;
    }

    auto events() noexcept -> core::events::bus * override {
        if (!world_open_ || !event_listener_available_) {
            return nullptr;
        }
        return &event_bus_;
    }

    auto items() const noexcept -> const sim::item_table * override {
        if (!world_open_ || !item_rules_available_) {
            return nullptr;
        }
        return &item_table_;
    }

    auto entities() const noexcept
        -> const std::map<sim::entity_id, sim::entity_state> * override {
        return nullptr;
    }

    auto add_ticket(sim::chunk_pos pos, sim::ticket_kind kind)
        -> status override {
        if (!world_open_) {
            return contract_status("add_ticket", "the world is not open");
        }
        if (world_provider().table().add_ticket == nullptr) {
            return contract_status(
                "add_ticket",
                "the provider does not implement the ticket calls");
        }
        auto abi_pos{to_core_chunk_pos(pos)};
        auto added{world_provider().add_ticket(
            abi_pos, static_cast<services::world::ticket_kind>(kind))};
        if (!added) {
            return provider_failure("add_ticket",
                                    static_cast<std::uint32_t>(added.error()));
        }
        return status_ok();
    }

    auto ticket_count(sim::chunk_pos pos) const noexcept
        -> std::size_t override {
        if (!world_open_ || world_provider().table().ticket_count == nullptr) {
            return 0;
        }
        auto abi_pos{to_core_chunk_pos(pos)};
        return static_cast<std::size_t>(world_provider().ticket_count(abi_pos));
    }

    auto hold_ticket(sim::chunk_pos pos, sim::ticket_kind kind)
        -> status override {
        if (!world_open_) {
            return contract_status("hold_ticket", "the world is not open");
        }
        if (world_provider().table().hold_ticket == nullptr) {
            return contract_status(
                "hold_ticket",
                "the provider does not implement the ticket calls");
        }
        auto abi_pos{to_core_chunk_pos(pos)};
        auto held{world_provider().hold_ticket(
            abi_pos, static_cast<services::world::ticket_kind>(kind))};
        if (!held) {
            return provider_failure("hold_ticket",
                                    static_cast<std::uint32_t>(held.error()));
        }
        return status_ok();
    }

    auto remove_ticket(sim::chunk_pos pos) -> status override {
        if (!world_open_) {
            return contract_status("remove_ticket", "the world is not open");
        }
        if (world_provider().table().remove_ticket == nullptr) {
            return contract_status(
                "remove_ticket",
                "the provider does not implement the ticket calls");
        }
        auto abi_pos{to_core_chunk_pos(pos)};
        auto removed{world_provider().remove_ticket(abi_pos)};
        if (!removed) {
            return provider_failure(
                "remove_ticket", static_cast<std::uint32_t>(removed.error()));
        }
        return status_ok();
    }

    auto unload_chunks(std::span<const sim::chunk_pos> positions, bool commit)
        -> status override {
        if (!world_open_) {
            return contract_status("unload_chunks", "the world is not open");
        }
        if (world_provider().table().unload_chunks == nullptr) {
            return contract_status(
                "unload_chunks",
                "the provider does not implement the residency calls");
        }
        std::vector<core::chunk_pos> batch{};
        batch.reserve(positions.size());
        for (const auto &pos : positions) {
            batch.push_back(to_core_chunk_pos(pos));
        }
        auto unloaded{world_provider().unload_chunks(batch, commit)};
        if (!unloaded) {
            return provider_failure(
                "unload_chunks", static_cast<std::uint32_t>(unloaded.error()));
        }
        for (const auto &pos : positions) {
            chunk_cache_.erase(pos);
        }
        return status_ok();
    }

    auto resident_chunks() const -> std::vector<sim::chunk_pos> override {
        std::vector<sim::chunk_pos> out{};
        if (!world_open_ ||
            world_provider().table().resident_count == nullptr ||
            world_provider().table().resident_at == nullptr) {
            return out;
        }
        const auto count{world_provider().resident_count()};
        out.reserve(static_cast<std::size_t>(count));
        for (std::uint64_t index{0}; index < count; ++index) {
            auto pos{core::make_chunk_pos()};
            auto read{world_provider().resident_at(index, pos)};
            if (!read) {
                break;
            }
            out.push_back(sim::chunk_pos{pos.x, pos.z});
        }
        return out;
    }

    auto unticketed_chunks() const
        -> std::vector<sim::resident_column> override {
        std::vector<sim::resident_column> out{};
        if (!world_open_ ||
            world_provider().table().unticketed_count == nullptr ||
            world_provider().table().unticketed_at == nullptr) {
            return out;
        }
        const auto count{world_provider().unticketed_count()};
        out.reserve(static_cast<std::size_t>(count));
        for (std::uint64_t index{0}; index < count; ++index) {
            auto column{services::world::make_resident_column()};
            auto read{world_provider().unticketed_at(index, column)};
            if (!read) {
                break;
            }
            out.push_back(sim::resident_column{
                .pos = sim::chunk_pos{column.pos.x, column.pos.z},
                .dirty = column.dirty != 0,
            });
        }
        return out;
    }

    auto controls_residency() const noexcept -> bool override {
        if (!world_open_) {
            return false;
        }
        const auto &table{world_provider().table()};
        return table.hold_ticket != nullptr && table.remove_ticket != nullptr &&
               table.unload_chunks != nullptr &&
               table.resident_count != nullptr &&
               table.resident_at != nullptr &&
               table.unticketed_count != nullptr &&
               table.unticketed_at != nullptr;
    }

    auto player_count() -> result<std::uint32_t> override {
        if (sim_world_ == services::sim::sim_world{}) {
            return std::unexpected{
                contract_error("player_count", "the sim world is not open")};
        }
        if (sim_provider().table().player_count == nullptr) {
            return std::unexpected{player_gap("player_count")};
        }
        return sim_provider().player_count(sim_world_);
    }

    auto player_at(std::uint32_t index) -> result<player_projection> override {
        if (sim_world_ == services::sim::sim_world{}) {
            return std::unexpected{
                contract_error("player_at", "the sim world is not open")};
        }
        if (sim_provider().table().player_at == nullptr) {
            return std::unexpected{player_gap("player_at")};
        }
        auto projected{sim_provider().player_at(sim_world_, index)};
        if (!projected) {
            return std::unexpected{sim_failure(
                "player_at", static_cast<std::uint32_t>(projected.error()))};
        }
        return project_player(*projected);
    }

    auto player(std::uint64_t connection)
        -> result<player_projection> override {
        if (sim_world_ == services::sim::sim_world{}) {
            return std::unexpected{
                contract_error("player", "the sim world is not open")};
        }
        if (sim_provider().table().player_by_connection == nullptr) {
            return std::unexpected{player_gap("player")};
        }
        auto projected{
            sim_provider().player_by_connection(sim_world_, connection)};
        if (!projected) {
            return std::unexpected{
                sim_failure("player_by_connection",
                            static_cast<std::uint32_t>(projected.error()))};
        }
        return project_player(*projected);
    }

    auto player_by_entity(sim::entity_id id)
        -> result<player_projection> override {
        if (sim_world_ == services::sim::sim_world{}) {
            return std::unexpected{contract_error("player_by_entity",
                                                  "the sim world is not open")};
        }
        if (sim_provider().table().player_by_entity == nullptr) {
            return std::unexpected{player_gap("player_by_entity")};
        }
        auto projected{sim_provider().player_by_entity(sim_world_, id)};
        if (!projected) {
            return std::unexpected{
                sim_failure("player_by_entity",
                            static_cast<std::uint32_t>(projected.error()))};
        }
        return project_player(*projected);
    }

    auto add_player(sim::player_table::registration record)
        -> result<sim::entity_id> override {
        if (sim_world_ == services::sim::sim_world{}) {
            return std::unexpected{
                contract_error("add_player", "the sim world is not open")};
        }
        if (sim_provider().table().add_player == nullptr) {
            return std::unexpected{player_gap("add_player")};
        }
        const auto registration{make_player_registration(record)};
        auto added{sim_provider().add_player(sim_world_, registration)};
        if (!added) {
            return std::unexpected{sim_failure(
                "add_player", static_cast<std::uint32_t>(added.error()))};
        }
        return static_cast<sim::entity_id>(*added);
    }

    auto remove_player(std::uint64_t connection) -> result<bool> override {
        if (sim_world_ == services::sim::sim_world{}) {
            return std::unexpected{
                contract_error("remove_player", "the sim world is not open")};
        }
        if (sim_provider().table().remove_player == nullptr) {
            return std::unexpected{player_gap("remove_player")};
        }
        return sim_provider().remove_player(sim_world_, connection) != 0;
    }

    auto set_player_transform(std::uint64_t connection, double x, double y,
                              double z, float yaw, float pitch)
        -> status override {
        if (sim_world_ == services::sim::sim_world{}) {
            return contract_status("set_player_transform",
                                   "the sim world is not open");
        }
        if (sim_provider().table().set_player_transform == nullptr) {
            return std::unexpected{player_gap("set_player_transform")};
        }
        auto changed{sim_provider().set_player_transform(sim_world_, connection,
                                                         x, y, z, yaw, pitch)};
        if (!changed) {
            return std::unexpected{
                sim_failure("set_player_transform",
                            static_cast<std::uint32_t>(changed.error()))};
        }
        return status_ok();
    }

    auto submit_player_move(std::uint64_t connection, double x, double y,
                            double z, float yaw, float pitch, bool on_ground)
        -> result<player_move_outcome> override {
        if (sim_world_ == services::sim::sim_world{}) {
            return std::unexpected{contract_error("submit_player_move",
                                                  "the sim world is not open")};
        }
        if (sim_provider().table().submit_player_move == nullptr) {
            return std::unexpected{player_gap("submit_player_move")};
        }
        auto moved{sim_provider().submit_player_move(
            sim_world_, connection, x, y, z, yaw, pitch, on_ground)};
        if (!moved) {
            return std::unexpected{
                sim_failure("submit_player_move",
                            static_cast<std::uint32_t>(moved.error()))};
        }
        return player_move_outcome{
            .corrected = moved->corrected != 0,
            .x = moved->x,
            .y = moved->y,
            .z = moved->z,
            .yaw = moved->yaw,
            .pitch = moved->pitch,
            .view_distance = moved->view_distance,
        };
    }

    auto set_player_position(std::uint64_t connection, double x, double y,
                             double z) -> status override {
        if (sim_world_ == services::sim::sim_world{}) {
            return contract_status("set_player_position",
                                   "the sim world is not open");
        }
        if (sim_provider().table().set_player_position == nullptr) {
            return std::unexpected{player_gap("set_player_position")};
        }
        auto changed{sim_provider().set_player_position(sim_world_, connection,
                                                        x, y, z)};
        if (!changed) {
            return std::unexpected{
                sim_failure("set_player_position",
                            static_cast<std::uint32_t>(changed.error()))};
        }
        return status_ok();
    }

    auto set_player_view_distance(std::uint64_t connection,
                                  std::int32_t distance) -> status override {
        if (sim_world_ == services::sim::sim_world{}) {
            return contract_status("set_player_view_distance",
                                   "the sim world is not open");
        }
        if (sim_provider().table().set_player_view_distance == nullptr) {
            return std::unexpected{player_gap("set_player_view_distance")};
        }
        auto changed{sim_provider().set_player_view_distance(
            sim_world_, connection, distance)};
        if (!changed) {
            return std::unexpected{
                sim_failure("set_player_view_distance",
                            static_cast<std::uint32_t>(changed.error()))};
        }
        return status_ok();
    }

    auto move_player(std::uint64_t connection, double dx, double dy, double dz)
        -> result<bool> override {
        if (sim_world_ == services::sim::sim_world{}) {
            return std::unexpected{
                contract_error("move_player", "the sim world is not open")};
        }
        if (sim_provider().table().move_player == nullptr) {
            return std::unexpected{player_gap("move_player")};
        }
        auto moved{
            sim_provider().move_player(sim_world_, connection, dx, dy, dz)};
        if (!moved) {
            return std::unexpected{sim_failure(
                "move_player", static_cast<std::uint32_t>(moved.error()))};
        }
        return *moved != 0;
    }

    auto jump(std::uint64_t connection) -> status override {
        if (sim_world_ == services::sim::sim_world{}) {
            return contract_status("jump", "the sim world is not open");
        }
        if (sim_provider().table().jump == nullptr) {
            return std::unexpected{player_gap("jump")};
        }
        auto jumped{sim_provider().jump(sim_world_, connection)};
        if (!jumped) {
            return std::unexpected{sim_failure(
                "jump", static_cast<std::uint32_t>(jumped.error()))};
        }
        return status_ok();
    }

    auto set_player_food(std::uint64_t connection, std::int32_t food_level)
        -> status override {
        if (sim_world_ == services::sim::sim_world{}) {
            return contract_status("set_player_food",
                                   "the sim world is not open");
        }
        if (sim_provider().table().set_player_food == nullptr) {
            return std::unexpected{player_gap("set_player_food")};
        }
        auto changed{
            sim_provider().set_player_food(sim_world_, connection, food_level)};
        if (!changed) {
            return std::unexpected{
                sim_failure("set_player_food",
                            static_cast<std::uint32_t>(changed.error()))};
        }
        return status_ok();
    }

    auto add_player_experience(std::uint64_t connection, std::int32_t points)
        -> result<std::int32_t> override {
        if (sim_world_ == services::sim::sim_world{}) {
            return std::unexpected{contract_error("add_player_experience",
                                                  "the sim world is not open")};
        }
        if (sim_provider().table().add_player_experience == nullptr) {
            return std::unexpected{player_gap("add_player_experience")};
        }
        auto level{sim_provider().add_player_experience(sim_world_, connection,
                                                        points)};
        if (!level) {
            return std::unexpected{
                sim_failure("add_player_experience",
                            static_cast<std::uint32_t>(level.error()))};
        }
        return *level;
    }

    auto set_player_on_ground(std::uint64_t connection, bool value)
        -> status override {
        if (sim_world_ == services::sim::sim_world{}) {
            return contract_status("set_player_on_ground",
                                   "the sim world is not open");
        }
        if (sim_provider().table().set_player_on_ground == nullptr) {
            return std::unexpected{player_gap("set_player_on_ground")};
        }
        auto changed{
            sim_provider().set_player_on_ground(sim_world_, connection, value)};
        if (!changed) {
            return std::unexpected{
                sim_failure("set_player_on_ground",
                            static_cast<std::uint32_t>(changed.error()))};
        }
        return status_ok();
    }

    auto set_player_health(std::uint64_t connection, float health)
        -> status override {
        if (sim_world_ == services::sim::sim_world{}) {
            return contract_status("set_player_health",
                                   "the sim world is not open");
        }
        if (sim_provider().table().set_player_health == nullptr) {
            return std::unexpected{player_gap("set_player_health")};
        }
        auto changed{
            sim_provider().set_player_health(sim_world_, connection, health)};
        if (!changed) {
            return std::unexpected{
                sim_failure("set_player_health",
                            static_cast<std::uint32_t>(changed.error()))};
        }
        return status_ok();
    }

    auto set_player_game_mode(std::uint64_t connection, std::uint32_t mode)
        -> status override {
        if (sim_world_ == services::sim::sim_world{}) {
            return contract_status("set_player_game_mode",
                                   "the sim world is not open");
        }
        if (sim_provider().table().set_player_game_mode == nullptr) {
            return std::unexpected{player_gap("set_player_game_mode")};
        }
        auto changed{
            sim_provider().set_player_game_mode(sim_world_, connection, mode)};
        if (!changed) {
            return std::unexpected{
                sim_failure("set_player_game_mode",
                            static_cast<std::uint32_t>(changed.error()))};
        }
        return status_ok();
    }

    auto set_player_input(std::uint64_t connection, std::uint8_t flags)
        -> status override {
        if (sim_world_ == services::sim::sim_world{}) {
            return contract_status("set_player_input",
                                   "the sim world is not open");
        }
        if (sim_provider().table().set_player_input == nullptr) {
            return std::unexpected{player_gap("set_player_input")};
        }
        auto changed{
            sim_provider().set_player_input(sim_world_, connection, flags)};
        if (!changed) {
            return std::unexpected{
                sim_failure("set_player_input",
                            static_cast<std::uint32_t>(changed.error()))};
        }
        return status_ok();
    }

    auto set_player_flying(std::uint64_t connection, bool value)
        -> status override {
        if (sim_world_ == services::sim::sim_world{}) {
            return contract_status("set_player_flying",
                                   "the sim world is not open");
        }
        if (sim_provider().table().set_player_flying == nullptr) {
            return std::unexpected{player_gap("set_player_flying")};
        }
        auto changed{
            sim_provider().set_player_flying(sim_world_, connection, value)};
        if (!changed) {
            return std::unexpected{
                sim_failure("set_player_flying",
                            static_cast<std::uint32_t>(changed.error()))};
        }
        return status_ok();
    }

    auto set_player_selected_slot(std::uint64_t connection, std::uint8_t slot)
        -> status override {
        if (sim_world_ == services::sim::sim_world{}) {
            return contract_status("set_player_selected_slot",
                                   "the sim world is not open");
        }
        if (sim_provider().table().set_player_selected_slot == nullptr) {
            return std::unexpected{player_gap("set_player_selected_slot")};
        }
        auto changed{sim_provider().set_player_selected_slot(sim_world_,
                                                             connection, slot)};
        if (!changed) {
            return std::unexpected{
                sim_failure("set_player_selected_slot",
                            static_cast<std::uint32_t>(changed.error()))};
        }
        return status_ok();
    }

    auto damage_player(std::uint64_t connection, std::uint32_t source,
                       float amount, std::uint64_t attacker)
        -> result<bool> override {
        if (sim_world_ == services::sim::sim_world{}) {
            return std::unexpected{
                contract_error("damage_player", "the sim world is not open")};
        }
        if (sim_provider().table().damage_player == nullptr) {
            return std::unexpected{player_gap("damage_player")};
        }
        auto damaged{sim_provider().damage_player(sim_world_, connection,
                                                  source, amount, attacker)};
        if (!damaged) {
            return std::unexpected{sim_failure(
                "damage_player", static_cast<std::uint32_t>(damaged.error()))};
        }
        return *damaged != 0;
    }

    auto respawn_player(std::uint64_t connection, double x, double y, double z,
                        float yaw, float pitch) -> status override {
        if (sim_world_ == services::sim::sim_world{}) {
            return contract_status("respawn_player",
                                   "the sim world is not open");
        }
        if (sim_provider().table().respawn_player == nullptr) {
            return std::unexpected{player_gap("respawn_player")};
        }
        auto respawned{sim_provider().respawn_player(sim_world_, connection, x,
                                                     y, z, yaw, pitch)};
        if (!respawned) {
            return std::unexpected{
                sim_failure("respawn_player",
                            static_cast<std::uint32_t>(respawned.error()))};
        }
        return status_ok();
    }

    auto add_item(std::uint64_t connection, std::string_view item,
                  std::uint32_t count) -> status override {
        if (sim_world_ == services::sim::sim_world{}) {
            return contract_status("add_item", "the sim world is not open");
        }
        if (sim_provider().table().add_item == nullptr) {
            return std::unexpected{player_gap("add_item")};
        }
        auto added{
            sim_provider().add_item(sim_world_, connection, item, count)};
        if (!added) {
            return std::unexpected{sim_failure(
                "add_item", static_cast<std::uint32_t>(added.error()))};
        }
        return status_ok();
    }

    auto remove_item(std::uint64_t connection, std::string_view item,
                     std::uint32_t count) -> result<bool> override {
        if (sim_world_ == services::sim::sim_world{}) {
            return std::unexpected{
                contract_error("remove_item", "the sim world is not open")};
        }
        if (sim_provider().table().remove_item == nullptr) {
            return std::unexpected{player_gap("remove_item")};
        }
        auto removed{
            sim_provider().remove_item(sim_world_, connection, item, count)};
        if (!removed) {
            return std::unexpected{sim_failure(
                "remove_item", static_cast<std::uint32_t>(removed.error()))};
        }
        return *removed != 0;
    }

    auto damage_item(std::uint64_t connection, std::size_t index,
                     std::uint32_t amount)
        -> result<sim::damage_result> override {
        if (sim_world_ == services::sim::sim_world{}) {
            return std::unexpected{
                contract_error("damage_item", "the sim world is not open")};
        }
        if (sim_provider().table().damage_item == nullptr) {
            return std::unexpected{player_gap("damage_item")};
        }
        auto damaged{sim_provider().damage_item(
            sim_world_, connection, static_cast<std::uint32_t>(index), amount)};
        if (!damaged) {
            return std::unexpected{sim_failure(
                "damage_item", static_cast<std::uint32_t>(damaged.error()))};
        }
        return static_cast<sim::damage_result>(damaged.value());
    }

    auto player_inventory(std::uint64_t connection)
        -> result<std::vector<sim::item_stack>> override {
        if (sim_world_ == services::sim::sim_world{}) {
            return std::unexpected{contract_error("player_inventory",
                                                  "the sim world is not open")};
        }
        if (sim_provider().table().player_inventory_count == nullptr ||
            sim_provider().table().player_inventory_at == nullptr) {
            return std::unexpected{player_gap("player_inventory")};
        }
        auto count{
            sim_provider().player_inventory_count(sim_world_, connection)};
        if (!count) {
            return std::unexpected{
                sim_failure("player_inventory_count",
                            static_cast<std::uint32_t>(count.error()))};
        }
        std::vector<sim::item_stack> inventory{};
        inventory.reserve(*count);
        for (std::uint32_t index{0}; index < *count; ++index) {
            auto projected{services::sim::make_inventory_item()};
            auto read{sim_provider().player_inventory_at(sim_world_, connection,
                                                         index, projected)};
            if (!read) {
                return std::unexpected{
                    sim_failure("player_inventory_at",
                                static_cast<std::uint32_t>(read.error()))};
            }
            auto stack{decode_inventory_item(projected)};
            if (!stack) {
                return std::unexpected{std::move(stack.error())};
            }
            inventory.push_back(std::move(*stack));
        }
        return inventory;
    }

    auto player_inventory_at(std::uint64_t connection, std::size_t index)
        -> result<sim::item_stack> override {
        if (sim_world_ == services::sim::sim_world{}) {
            return std::unexpected{contract_error("player_inventory_at",
                                                  "the sim world is not open")};
        }
        if (sim_provider().table().player_inventory_at == nullptr) {
            return std::unexpected{player_gap("player_inventory_at")};
        }
        if (index > std::numeric_limits<std::uint32_t>::max()) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                fmt::format("inventory slot {} is outside the slot range",
                            index))};
        }
        auto projected{services::sim::make_inventory_item()};
        auto read{sim_provider().player_inventory_at(
            sim_world_, connection, static_cast<std::uint32_t>(index),
            projected)};
        if (!read) {
            return std::unexpected{
                sim_failure("player_inventory_at",
                            static_cast<std::uint32_t>(read.error()))};
        }
        return decode_inventory_item(projected);
    }

    auto set_player_inventory_slot(std::uint64_t connection, std::size_t index,
                                   const sim::item_stack &stack)
        -> status override {
        if (sim_world_ == services::sim::sim_world{}) {
            return contract_status("set_player_inventory_slot",
                                   "the sim world is not open");
        }
        if (sim_provider().table().set_player_inventory_at == nullptr) {
            return std::unexpected{player_gap("set_player_inventory_slot")};
        }
        auto encoded{services::sim::make_inventory_item()};
        encoded.item = abi::to_borrowed(stack.item);
        encoded.count = stack.count;
        encoded.damage = sim::stack_damage(stack);
        const auto *custom{sim::stack_custom_name(stack)};
        encoded.custom_name = custom != nullptr
                                  ? abi::to_borrowed(*custom)
                                  : abi::to_borrowed(std::string_view{});
        std::vector<services::sim::inventory_enchantment> enchantments{};
        if (const auto *entries{sim::stack_enchantments(stack)};
            entries != nullptr) {
            enchantments.reserve(entries->size());
            for (const auto &entry : *entries) {
                auto projected{services::sim::make_inventory_enchantment()};
                projected.name = abi::to_borrowed(entry.enchantment);
                projected.level = entry.level;
                enchantments.push_back(projected);
            }
        }
        encoded.enchantments.data = enchantments.data();
        encoded.enchantments.len = enchantments.size();
        auto applied{sim_provider().set_player_inventory_at(
            sim_world_, connection, static_cast<std::uint32_t>(index),
            encoded)};
        if (!applied) {
            return std::unexpected{
                sim_failure("set_player_inventory_at",
                            static_cast<std::uint32_t>(applied.error()))};
        }
        return status_ok();
    }

    auto set_spawn_point(const sim::world::spawn_point &point)
        -> status override {
        if (sim_world_ == services::sim::sim_world{}) {
            return contract_status("set_spawn_point",
                                   "the sim world is not open");
        }
        if (sim_provider().table().set_spawn_point == nullptr) {
            return std::unexpected{player_gap("set_spawn_point")};
        }
        auto applied{sim_provider().set_spawn_point(
            sim_world_, point.x, point.y, point.z, point.yaw, point.pitch)};
        if (!applied) {
            return std::unexpected{
                sim_failure("set_spawn_point",
                            static_cast<std::uint32_t>(applied.error()))};
        }
        return status_ok();
    }

    auto set_difficulty(std::uint32_t value) -> status override {
        if (sim_world_ == services::sim::sim_world{}) {
            return contract_status("set_difficulty",
                                   "the sim world is not open");
        }
        if (sim_provider().table().set_difficulty == nullptr) {
            return std::unexpected{player_gap("set_difficulty")};
        }
        auto applied{sim_provider().set_difficulty(sim_world_, value)};
        if (!applied) {
            return std::unexpected{sim_failure(
                "set_difficulty", static_cast<std::uint32_t>(applied.error()))};
        }
        return status_ok();
    }

    auto set_hardcore(bool value) -> status override {
        if (sim_world_ == services::sim::sim_world{}) {
            return contract_status("set_hardcore", "the sim world is not open");
        }
        if (sim_provider().table().set_hardcore == nullptr) {
            return std::unexpected{player_gap("set_hardcore")};
        }
        auto applied{sim_provider().set_hardcore(sim_world_, value)};
        if (!applied) {
            return std::unexpected{sim_failure(
                "set_hardcore", static_cast<std::uint32_t>(applied.error()))};
        }
        return status_ok();
    }

    auto spawn_entity(std::string_view type, double x, double y, double z)
        -> result<sim::entity_id> override {
        if (sim_world_ == services::sim::sim_world{}) {
            return std::unexpected{
                contract_error("spawn_entity", "the sim world is not open")};
        }
        auto spawned{sim_provider().spawn_entity(sim_world_, type, x, y, z)};
        if (!spawned) {
            return std::unexpected{make_error(
                error_code::io_error,
                fmt::format("refrain:sim spawn_entity failed ({})",
                            static_cast<std::uint32_t>(spawned.error())))};
        }
        return *spawned;
    }

    auto remove_entity(sim::entity_id id) -> bool override {
        return sim_world_ != services::sim::sim_world{} &&
               sim_provider().remove_entity(sim_world_, id);
    }

    auto entity_count() -> result<std::uint32_t> override {
        if (sim_world_ == services::sim::sim_world{}) {
            return std::unexpected{
                contract_error("entity_count", "the sim world is not open")};
        }
        if (sim_provider().table().entity_count == nullptr) {
            return std::unexpected{contract_error(
                "entity_count",
                "the provider does not implement the entity projection")};
        }
        return sim_provider().entity_count(sim_world_);
    }

    auto entity_at(std::uint32_t index) -> result<entity_projection> override {
        if (sim_world_ == services::sim::sim_world{}) {
            return std::unexpected{
                contract_error("entity_at", "the sim world is not open")};
        }
        if (sim_provider().table().entity_at == nullptr) {
            return std::unexpected{contract_error(
                "entity_at",
                "the provider does not implement the entity projection")};
        }
        auto projected{sim_provider().entity_at(sim_world_, index)};
        if (!projected) {
            return std::unexpected{sim_failure(
                "entity_at", static_cast<std::uint32_t>(projected.error()))};
        }
        if (projected->struct_size != REFRAIN_SERVICES_SIM_ENTITY_INFO_SIZE) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                fmt::format("refrain:sim entity projection {} has layout "
                            "size {}, expected {}",
                            index, projected->struct_size,
                            REFRAIN_SERVICES_SIM_ENTITY_INFO_SIZE))};
        }
        return entity_projection{
            .id = projected->id,
            .type = std::string{abi::as_string_view(projected->type)},
            .x = projected->x,
            .y = projected->y,
            .z = projected->z,
        };
    }

    auto block_at(const sim::block_pos &pos) const noexcept
        -> sim::block_state_id override {
        if (!world_open_) {
            return sim::air_block;
        }
        auto abi_pos{core::make_block_pos()};
        abi_pos.x = pos.x;
        abi_pos.y = pos.y;
        abi_pos.z = pos.z;
        return world_provider().block_at(abi_pos);
    }

    auto set_block(const sim::block_pos &pos, sim::block_state_id value)
        -> status override {
        const sim::block_change change{
            .pos = pos, .old_state = block_at(pos), .new_state = value};
        auto applied{set_blocks(std::span{&change, 1})};
        if (!applied) {
            return std::unexpected{applied.error()};
        }
        return status_ok();
    }

    auto set_blocks(std::span<const sim::block_change> changes)
        -> result<std::size_t> override {
        if (sim_world_ == services::sim::sim_world{}) {
            return std::unexpected{
                contract_error("set_blocks", "the sim world is not open")};
        }
        std::vector<core::block_change> batch{};
        batch.reserve(changes.size());
        for (const auto &change : changes) {
            auto abi_change{core::make_block_change()};
            abi_change.pos.x = change.pos.x;
            abi_change.pos.y = change.pos.y;
            abi_change.pos.z = change.pos.z;
            abi_change.old_state = change.old_state;
            abi_change.new_state = change.new_state;
            batch.push_back(abi_change);
        }
        auto applied{sim_provider().set_blocks(sim_world_, batch)};
        if (!applied) {
            return std::unexpected{make_error(
                error_code::io_error,
                fmt::format("refrain:sim set_blocks failed ({})",
                            static_cast<std::uint32_t>(applied.error())))};
        }
        return static_cast<std::size_t>(*applied);
    }

    auto block_key(sim::block_state_id state) const
        -> std::string_view override {
        if (!world_open_ || world_provider().table().block_key == nullptr) {
            return {};
        }
        return world_provider().block_key(state);
    }

    auto intern_block(std::string key) -> result<sim::block_state_id> override {
        if (!world_open_) {
            return std::unexpected{
                contract_error("intern_block", "the world is not open")};
        }
        if (world_provider().table().intern_block == nullptr) {
            return std::unexpected{contract_error(
                "intern_block",
                "the provider does not implement the block-key registry")};
        }
        auto interned{world_provider().intern_block(key)};
        if (!interned) {
            return std::unexpected{world_failure(
                "intern_block", static_cast<std::uint32_t>(interned.error()))};
        }
        return static_cast<sim::block_state_id>(*interned);
    }

    auto block_state_count() const noexcept -> std::size_t override {
        if (!world_open_ ||
            world_provider().table().block_state_count == nullptr) {
            return 0;
        }
        return static_cast<std::size_t>(world_provider().block_state_count());
    }

    auto chunk_stored(const sim::chunk_pos &pos) -> result<bool> override {
        if (!world_open_) {
            return std::unexpected{
                contract_error("chunk_stored", "the world is not open")};
        }
        if (world_provider().table().chunk_stored == nullptr) {
            return std::unexpected{contract_error(
                "chunk_stored",
                "the provider does not implement the stored-chunk query")};
        }
        auto abi_pos{to_core_chunk_pos(pos)};
        return world_provider().chunk_stored(abi_pos) != 0;
    }

    auto chunk_load(const sim::chunk_pos &pos)
        -> result<sim::chunk *> override {
        if (!world_open_) {
            return std::unexpected{
                contract_error("chunk_load", "the world is not open")};
        }
        if (world_provider().table().chunk_payload == nullptr ||
            world_provider().table().intern_block == nullptr) {
            return std::unexpected{contract_error(
                "chunk_load",
                "the provider does not implement the chunk payload and "
                "block-key registry calls")};
        }
        auto abi_pos{to_core_chunk_pos(pos)};
        if (const auto found{chunk_cache_.find(pos)};
            found != chunk_cache_.end() &&
            world_provider().table().chunk_revision != nullptr &&
            world_provider().table().chunk_dirty != nullptr) {
            auto revision{world_provider().chunk_revision(abi_pos)};
            if (!revision) {
                return std::unexpected{world_failure(
                    "chunk_revision",
                    static_cast<std::uint32_t>(revision.error()))};
            }
            if (*revision == found->second.revision) {
                auto dirty{world_provider().chunk_dirty(abi_pos)};
                if (!dirty) {
                    return std::unexpected{world_failure(
                        "chunk_dirty",
                        static_cast<std::uint32_t>(dirty.error()))};
                }
                found->second.dirty = *dirty;
                return &found->second;
            }
        }
        auto payload{world_provider().chunk_payload(abi_pos)};
        if (!payload) {
            return std::unexpected{world_failure(
                "chunk_payload", static_cast<std::uint32_t>(payload.error()))};
        }
        if (const auto found{chunk_cache_.find(pos)};
            found != chunk_cache_.end() &&
            found->second.revision == payload->revision) {
            found->second.dirty = payload->dirty != 0;
            return &found->second;
        }
        const auto bytes{abi::as_bytes(payload->payload)};
        auto decoded{refrain::world::decode_chunk(std::span<const std::byte>{
            reinterpret_cast<const std::byte *>(bytes.data()), bytes.size()})};
        if (!decoded) {
            return std::unexpected{std::move(decoded.error())};
        }
        auto interned{sim::decode_runtime_chunk(
            std::move(*decoded), pos,
            [this](std::string_view key) -> result<sim::block_state_id> {
                auto id{world_provider().intern_block(key)};
                if (!id) {
                    return std::unexpected{
                        world_failure("intern_block",
                                      static_cast<std::uint32_t>(id.error()))};
                }
                return static_cast<sim::block_state_id>(*id);
            })};
        if (!interned) {
            return std::unexpected{std::move(interned.error())};
        }
        interned->revision = payload->revision;
        interned->dirty = payload->dirty != 0;
        auto inserted{chunk_cache_.insert_or_assign(pos, std::move(*interned))};
        return &inserted.first->second;
    }

    auto chunk_insert(const sim::chunk_pos &pos, sim::storage_chunk column)
        -> result<sim::chunk *> override {
        if (!world_open_) {
            return std::unexpected{
                contract_error("chunk_insert", "the world is not open")};
        }
        if (world_provider().table().chunk_insert == nullptr) {
            return std::unexpected{contract_error(
                "chunk_insert",
                "the provider does not implement the chunk insert call")};
        }
        auto payload{refrain::world::encode_chunk(
            column, nullptr, true,
            refrain::world::chunk_palette_mode::inline_keys)};
        if (!payload) {
            return std::unexpected{std::move(payload.error())};
        }
        const auto bytes{std::span<const std::uint8_t>{
            reinterpret_cast<const std::uint8_t *>(payload->data()),
            payload->size()}};
        auto abi_pos{to_core_chunk_pos(pos)};
        auto inserted{world_provider().chunk_insert(abi_pos, bytes)};
        if (!inserted) {
            return std::unexpected{world_failure(
                "chunk_insert", static_cast<std::uint32_t>(inserted.error()))};
        }
        chunk_cache_.erase(pos);
        return chunk_load(pos);
    }

    auto write_chunk(const sim::chunk_pos &pos,
                     const sim::storage_chunk &column) -> status override {
        if (storage_world_ == core::storage_world{}) {
            return contract_status("write_chunk",
                                   "the storage world is not open");
        }
        auto payload{world::encode_chunk(
            column, nullptr, true, world::chunk_palette_mode::inline_keys)};
        if (!payload) {
            return std::unexpected{std::move(payload.error())};
        }
        auto key{services::storage::make_chunk_key()};
        key.pos.x = pos.x;
        key.pos.z = pos.z;
        key.format_version = world::chunk_format_version;
        const auto bytes{std::span<const std::uint8_t>{
            reinterpret_cast<const std::uint8_t *>(payload->data()),
            payload->size()}};
        auto written{
            storage_provider().write_chunk(storage_world_, key, bytes)};
        if (!written) {
            return std::unexpected{make_error(
                error_code::io_error,
                fmt::format("refrain:storage write_chunk failed ({})",
                            static_cast<std::uint32_t>(written.error())))};
        }
        return status_ok();
    }

    auto commit() -> status override {
        if (storage_world_ == core::storage_world{}) {
            return contract_status("commit", "the storage world is not open");
        }
        auto synced{storage_provider().sync(storage_world_)};
        if (!synced) {
            return std::unexpected{make_error(
                error_code::io_error,
                fmt::format("refrain:storage sync failed ({})",
                            static_cast<std::uint32_t>(synced.error())))};
        }
        return status_ok();
    }

    auto snapshot_pending()
        -> result<std::vector<sim::pending_snapshot>> override {
        if (!world_open_) {
            return std::unexpected{
                contract_error("snapshot_pending", "the world is not open")};
        }
        const auto &table{world_provider().table()};
        if (table.mark_clean == nullptr) {
            return std::unexpected{
                contract_error("snapshot_pending",
                               "the provider does not implement dirty chunk "
                               "acknowledgements")};
        }
        const bool capture{table.snapshot_capture != nullptr &&
                           table.snapshot_encode != nullptr &&
                           table.snapshot_release != nullptr};
        if (capture) {
            auto batch{world_provider().snapshot_capture()};
            if (!batch) {
                return std::unexpected{
                    world_failure("snapshot_capture",
                                  static_cast<std::uint32_t>(batch.error()))};
            }
            if (batch->entries.len != 0 && batch->entries.data == nullptr) {
                return std::unexpected{make_error(
                    error_code::invalid_argument,
                    "snapshot capture returned entries without a backing "
                    "slice")};
            }
            const auto release_batch = [this, &batch]() noexcept {
                if (world_provider().table().snapshot_release == nullptr) {
                    return;
                }
                for (std::uint64_t index{0}; index < batch->entries.len;
                     ++index) {
                    const auto token{batch->entries.data[index].token};
                    if (token != 0) {
                        world_provider().snapshot_release(token);
                    }
                }
            };
            std::vector<sim::pending_snapshot> out{};
            out.reserve(static_cast<std::size_t>(batch->entries.len));
            for (std::uint64_t index{0}; index < batch->entries.len; ++index) {
                const auto &entry{batch->entries.data[index]};
                if (entry.struct_size !=
                    REFRAIN_SERVICES_WORLD_SNAPSHOT_CAPTURE_ENTRY_SIZE) {
                    release_batch();
                    return std::unexpected{make_error(
                        error_code::invalid_argument,
                        fmt::format(
                            "snapshot capture entry {} has layout "
                            "size {}, expected {}",
                            index, entry.struct_size,
                            REFRAIN_SERVICES_WORLD_SNAPSHOT_CAPTURE_ENTRY_SIZE))};
                }
                if (entry.token == 0) {
                    release_batch();
                    return std::unexpected{make_error(
                        error_code::invalid_argument,
                        fmt::format("snapshot capture entry {} carries no "
                                    "token",
                                    index))};
                }
                sim::pending_snapshot pending{};
                pending.pos = sim::chunk_pos{entry.pos.x, entry.pos.z};
                pending.column.pos = pending.pos;
                pending.revision = entry.revision;
                pending.level = entry.zstd_level;
                pending.capture_token = entry.token;
                out.push_back(std::move(pending));
            }
            return out;
        }
        if (table.snapshot_pending == nullptr) {
            return std::unexpected{contract_error(
                "snapshot_pending",
                "the provider does not implement snapshot capture")};
        }
        auto batch{world_provider().snapshot_pending()};
        if (!batch) {
            return std::unexpected{world_failure(
                "snapshot_pending", static_cast<std::uint32_t>(batch.error()))};
        }
        std::vector<sim::pending_snapshot> out{};
        out.reserve(static_cast<std::size_t>(batch->entries.len));
        for (std::uint64_t index{0}; index < batch->entries.len; ++index) {
            const auto &entry{batch->entries.data[index]};
            if (entry.struct_size !=
                REFRAIN_SERVICES_WORLD_SNAPSHOT_PAYLOAD_SIZE) {
                return std::unexpected{make_error(
                    error_code::invalid_argument,
                    fmt::format("snapshot payload {} has layout size {}, "
                                "expected {}",
                                index, entry.struct_size,
                                REFRAIN_SERVICES_WORLD_SNAPSHOT_PAYLOAD_SIZE))};
            }
            const auto bytes{abi::as_bytes(entry.payload)};
            auto storage{
                refrain::world::decode_chunk(std::span<const std::byte>{
                    reinterpret_cast<const std::byte *>(bytes.data()),
                    bytes.size()})};
            if (!storage) {
                return std::unexpected{make_error(
                    storage.error().code,
                    fmt::format("failed to decode the snapshot payload for "
                                "chunk {},{}: {}",
                                entry.pos.x, entry.pos.z,
                                storage.error().message))};
            }
            sim::pending_snapshot pending{};
            pending.pos = sim::chunk_pos{entry.pos.x, entry.pos.z};
            pending.revision = entry.revision;
            pending.level = entry.zstd_level;
            pending.column.pos = pending.pos;
            pending.column.y_pos = storage->y_pos;
            pending.column.storage = std::move(*storage);
            out.push_back(std::move(pending));
        }
        return out;
    }

    auto write_pending(std::span<const sim::pending_snapshot> pending)
        -> result<std::vector<sim::snapshot_entry>> override {
        if (storage_world_ == core::storage_world{}) {
            discard_pending(pending);
            return std::unexpected{contract_error(
                "write_pending", "the storage world is not open")};
        }
        std::vector<sim::snapshot_entry> written{};
        written.reserve(pending.size());
        const auto write_encoded = [this](const sim::chunk_pos &pos,
                                          std::span<const std::uint8_t> bytes,
                                          int level) -> status {
            auto key{services::storage::make_chunk_key()};
            key.pos.x = pos.x;
            key.pos.z = pos.z;
            key.format_version = world::chunk_format_version;
            if (storage_provider().table().write_chunk_level != nullptr) {
                auto stored{storage_provider().write_chunk_level(
                    storage_world_, key, bytes, level)};
                if (!stored) {
                    return std::unexpected{make_error(
                        error_code::io_error,
                        fmt::format(
                            "refrain:storage write_chunk_level failed "
                            "for chunk {},{} ({})",
                            pos.x, pos.z,
                            static_cast<std::uint32_t>(stored.error())))};
                }
                return status_ok();
            }
            auto stored{
                storage_provider().write_chunk(storage_world_, key, bytes)};
            if (!stored) {
                return std::unexpected{make_error(
                    error_code::io_error,
                    fmt::format(
                        "refrain:storage write_chunk failed for chunk {},{} "
                        "({})",
                        pos.x, pos.z,
                        static_cast<std::uint32_t>(stored.error())))};
            }
            return status_ok();
        };
        const auto release_tokens = [this,
                                     &pending](std::size_t from) noexcept {
            if (world_provider().table().snapshot_release == nullptr) {
                return;
            }
            for (std::size_t index{from}; index < pending.size(); ++index) {
                if (pending[index].capture_token != 0) {
                    world_provider().snapshot_release(
                        pending[index].capture_token);
                }
            }
        };
        for (std::size_t index{0}; index < pending.size(); ++index) {
            const auto &entry{pending[index]};
            if (entry.capture_token != 0) {
                if (world_provider().table().snapshot_encode == nullptr ||
                    world_provider().table().snapshot_release == nullptr) {
                    release_tokens(index);
                    return std::unexpected{contract_error(
                        "write_pending",
                        "the provider does not implement snapshot encoding")};
                }
                auto encoded{
                    world_provider().snapshot_encode(entry.capture_token)};
                if (!encoded) {
                    world_provider().snapshot_release(entry.capture_token);
                    release_tokens(index + 1);
                    return std::unexpected{world_failure(
                        "snapshot_encode",
                        static_cast<std::uint32_t>(encoded.error()))};
                }
                const auto bytes{abi::as_bytes(encoded->payload)};
                if (auto stored{write_encoded(entry.pos, bytes, entry.level)};
                    !stored) {
                    release_tokens(index + 1);
                    return std::unexpected{std::move(stored.error())};
                }
                written.push_back(sim::snapshot_entry{
                    .pos = entry.pos,
                    .revision = entry.revision,
                    .level = entry.level,
                });
                continue;
            }
            auto payload{refrain::world::encode_chunk(
                entry.column.storage, nullptr, true,
                refrain::world::chunk_palette_mode::inline_keys)};
            if (!payload) {
                release_tokens(index + 1);
                return std::unexpected{std::move(payload.error())};
            }
            const auto bytes{std::span<const std::uint8_t>{
                reinterpret_cast<const std::uint8_t *>(payload->data()),
                payload->size()}};
            if (auto stored{write_encoded(entry.pos, bytes, entry.level)};
                !stored) {
                release_tokens(index + 1);
                return std::unexpected{std::move(stored.error())};
            }
            written.push_back(sim::snapshot_entry{
                .pos = entry.pos,
                .chunk = entry.column.storage,
                .revision = entry.revision,
                .level = entry.level,
            });
        }
        auto synced{storage_provider().sync(storage_world_)};
        if (!synced) {
            return std::unexpected{make_error(
                error_code::io_error,
                fmt::format("refrain:storage sync failed ({})",
                            static_cast<std::uint32_t>(synced.error())))};
        }
        return written;
    }

    void discard_pending(
        std::span<const sim::pending_snapshot> pending) noexcept override {
        if (!world_open_ ||
            world_provider().table().snapshot_release == nullptr) {
            return;
        }
        for (const auto &entry : pending) {
            if (entry.capture_token != 0) {
                world_provider().snapshot_release(entry.capture_token);
            }
        }
    }

    void mark_clean(
        std::span<const sim::snapshot_entry> snapshot) noexcept override {
        if (!world_open_ || snapshot.empty() ||
            world_provider().table().mark_clean == nullptr) {
            return;
        }
        std::vector<services::world::snapshot_ack> acks{};
        acks.reserve(snapshot.size());
        for (const auto &entry : snapshot) {
            auto ack{services::world::make_snapshot_ack()};
            ack.pos = to_core_chunk_pos(entry.pos);
            ack.revision = entry.revision;
            acks.push_back(ack);
            if (const auto cached{chunk_cache_.find(entry.pos)};
                cached != chunk_cache_.end() &&
                cached->second.revision == entry.revision) {
                cached->second.dirty = false;
            }
        }
        world_provider().mark_clean(acks);
    }

    auto flush() -> status override {
        auto pending{snapshot_pending()};
        if (!pending) {
            return std::unexpected{std::move(pending.error())};
        }
        if (!pending->empty()) {
            auto written{write_pending(*pending)};
            if (!written) {
                return std::unexpected{std::move(written.error())};
            }
            mark_clean(*written);
        }
        if (world_provider().table().store_clock_state == nullptr) {
            return contract_status(
                "flush",
                "the world provider does not implement clock persistence");
        }
        if (auto persisted{world_provider().store_clock_state()}; !persisted) {
            return std::unexpected{
                world_failure("store_clock_state",
                              static_cast<std::uint32_t>(persisted.error()))};
        }
        return commit();
    }

    auto compact_stores() -> result<world::world_compact> override {
        if (!world_open_) {
            return std::unexpected{
                contract_error("compact_stores", "the world is not open")};
        }
        if (world_provider().table().compact_stores == nullptr) {
            return std::unexpected{contract_error(
                "compact_stores",
                "the provider does not implement store compaction")};
        }
        auto compacted{world_provider().compact_stores()};
        if (!compacted) {
            return std::unexpected{
                world_failure("compact_stores",
                              static_cast<std::uint32_t>(compacted.error()))};
        }
        const auto convert = [](const auto &source) {
            return world::object_store_stats{
                .objects = static_cast<std::size_t>(source.objects),
                .segments = static_cast<std::size_t>(source.segments),
                .live_bytes = source.live_bytes,
                .garbage_bytes = source.garbage_bytes,
            };
        };
        return world::world_compact{
            .objects = convert(compacted->objects),
            .blobs = convert(compacted->blobs),
            .repaired = compacted->repaired != 0,
        };
    }

    auto compact_regions(std::uint64_t min_bytes, std::uint32_t min_percent)
        -> result<std::size_t> override {
        if (!world_open_) {
            return std::unexpected{
                contract_error("compact_regions", "the world is not open")};
        }
        if (world_provider().table().compact_regions == nullptr) {
            return std::unexpected{contract_error(
                "compact_regions",
                "the provider does not implement region compaction")};
        }
        auto compacted{
            world_provider().compact_regions(min_bytes, min_percent)};
        if (!compacted) {
            return std::unexpected{
                world_failure("compact_regions",
                              static_cast<std::uint32_t>(compacted.error()))};
        }
        return static_cast<std::size_t>(*compacted);
    }

    auto rebuild_palette(unsigned threads)
        -> result<world::palette_maintenance_report> override {
        if (!world_open_) {
            return std::unexpected{
                contract_error("rebuild_palette", "the world is not open")};
        }
        if (world_provider().table().rebuild_palette == nullptr) {
            return std::unexpected{contract_error(
                "rebuild_palette",
                "the provider does not implement palette maintenance")};
        }
        auto rebuilt{world_provider().rebuild_palette(
            static_cast<std::uint32_t>(threads))};
        if (!rebuilt) {
            return std::unexpected{
                world_failure("rebuild_palette",
                              static_cast<std::uint32_t>(rebuilt.error()))};
        }
        chunk_cache_.clear();
        return world::palette_maintenance_report{
            .entries_before = static_cast<std::size_t>(rebuilt->entries_before),
            .entries_after = static_cast<std::size_t>(rebuilt->entries_after),
            .chunks = rebuilt->chunks,
            .regions = rebuilt->regions,
            .bytes_before = rebuilt->bytes_before,
            .bytes_after = rebuilt->bytes_after,
            .recovered = rebuilt->recovered != 0,
        };
    }

    auto store_valid() const noexcept -> bool override {
        return opened_ && storage_world_ != core::storage_world{} &&
               storage_provider().is_open(storage_world_);
    }

    void tick() noexcept override {
        if (sim_world_ != services::sim::sim_world{}) {
            static_cast<void>(sim_provider().tick(sim_world_));
        }
    }

    auto ticks() const noexcept -> std::int64_t override {
        return sim_world_ == services::sim::sim_world{}
                   ? 0
                   : sim_provider().ticks(sim_world_);
    }

    auto read_clock() -> result<clock_projection> override {
        if (!world_open_) {
            return std::unexpected{
                contract_error("read_clock", "the world is not open")};
        }
        if (world_provider().table().clock_state == nullptr) {
            return std::unexpected{contract_error(
                "read_clock",
                "the provider does not implement the clock calls")};
        }
        auto state{world_provider().clock_state()};
        if (!state) {
            return std::unexpected{world_failure(
                "read_clock", static_cast<std::uint32_t>(state.error()))};
        }
        if (state->struct_size != REFRAIN_SERVICES_WORLD_CLOCK_STATE_SIZE) {
            return std::unexpected{make_error(
                error_code::invalid_argument,
                fmt::format("refrain:world clock state has layout size {}, "
                            "expected {}",
                            state->struct_size,
                            REFRAIN_SERVICES_WORLD_CLOCK_STATE_SIZE))};
        }
        return clock_projection{
            .clock =
                sim::clock_snapshot{
                    .game_time = state->game_time,
                    .total_ticks = state->total_ticks,
                    .partial_tick = state->partial_tick,
                    .rate = state->rate,
                    .paused = state->paused != 0,
                },
            .weather =
                sim::weather_snapshot{
                    .raining = state->raining != 0,
                    .thundering = state->thundering != 0,
                    .rain_time = state->rain_time,
                    .thunder_time = state->thunder_time,
                    .clear_weather_time = state->clear_weather_time,
                    .rain_level = state->rain_level,
                    .thunder_level = state->thunder_level,
                },
        };
    }

    auto set_clock_ticks(std::int64_t ticks) -> status override {
        if (!world_open_) {
            return contract_status("set_clock_ticks", "the world is not open");
        }
        if (world_provider().table().set_clock_ticks == nullptr) {
            return contract_status(
                "set_clock_ticks",
                "the provider does not implement the clock calls");
        }
        auto changed{world_provider().set_clock_ticks(ticks)};
        if (!changed) {
            return provider_failure(
                "set_clock_ticks", static_cast<std::uint32_t>(changed.error()));
        }
        return status_ok();
    }

    auto add_clock_ticks(std::int64_t ticks) -> status override {
        if (!world_open_) {
            return contract_status("add_clock_ticks", "the world is not open");
        }
        if (world_provider().table().add_clock_ticks == nullptr) {
            return contract_status(
                "add_clock_ticks",
                "the provider does not implement the clock calls");
        }
        auto changed{world_provider().add_clock_ticks(ticks)};
        if (!changed) {
            return provider_failure(
                "add_clock_ticks", static_cast<std::uint32_t>(changed.error()));
        }
        return status_ok();
    }

    auto set_clock_paused(bool paused) -> status override {
        if (!world_open_) {
            return contract_status("set_clock_paused", "the world is not open");
        }
        if (world_provider().table().set_clock_paused == nullptr) {
            return contract_status(
                "set_clock_paused",
                "the provider does not implement the clock calls");
        }
        auto changed{world_provider().set_clock_paused(paused)};
        if (!changed) {
            return provider_failure(
                "set_clock_paused",
                static_cast<std::uint32_t>(changed.error()));
        }
        return status_ok();
    }

    auto set_weather(bool raining, bool thundering, std::int32_t clear_time,
                     std::int32_t rain_duration, std::int32_t thunder_duration)
        -> status override {
        if (!world_open_) {
            return contract_status("set_weather", "the world is not open");
        }
        if (world_provider().table().set_weather == nullptr) {
            return contract_status(
                "set_weather",
                "the provider does not implement the clock calls");
        }
        auto changed{world_provider().set_weather(
            raining, thundering, clear_time, rain_duration, thunder_duration)};
        if (!changed) {
            return provider_failure(
                "set_weather", static_cast<std::uint32_t>(changed.error()));
        }
        return status_ok();
    }

    auto state_hash() const -> data::digest32 override {
        if (sim_world_ == services::sim::sim_world{}) {
            return {};
        }
        const auto hex{sim_provider().state_hash(sim_world_)};
        auto parsed{data::parse_digest(hex)};
        if (!parsed) {
            return {};
        }
        return *parsed;
    }

    auto take_light_changes()
        -> std::vector<sim::light_section_change> override {
        std::vector<sim::light_section_change> out{};
        if (sim_world_ == services::sim::sim_world{} ||
            sim_provider().table().take_light_changes == nullptr) {
            return out;
        }
        auto batch{sim_provider().take_light_changes(sim_world_)};
        if (!batch) {
            log_world.debug(
                "failed to drain the light changes: {}",
                sim_failure("take_light_changes",
                            static_cast<std::uint32_t>(batch.error()))
                    .message);
            return out;
        }
        if (batch->struct_size !=
            REFRAIN_SERVICES_SIM_LIGHT_CHANGE_BATCH_SIZE) {
            log_world.debug(
                "refrain:sim light change batch has layout size {}, expected "
                "{}",
                batch->struct_size,
                REFRAIN_SERVICES_SIM_LIGHT_CHANGE_BATCH_SIZE);
            return out;
        }
        if (batch->entries.data == nullptr && batch->entries.len != 0) {
            log_world.debug(
                "refrain:sim light change batch carries entries without a "
                "backing slice");
            return out;
        }
        out.reserve(static_cast<std::size_t>(batch->entries.len));
        for (std::uint64_t index{0}; index < batch->entries.len; ++index) {
            const auto &entry{batch->entries.data[index]};
            if (entry.struct_size !=
                REFRAIN_SERVICES_SIM_LIGHT_SECTION_CHANGE_SIZE) {
                log_world.debug(
                    "refrain:sim light change {} has layout size {}, "
                    "expected {}",
                    index, entry.struct_size,
                    REFRAIN_SERVICES_SIM_LIGHT_SECTION_CHANGE_SIZE);
                out.clear();
                return out;
            }
            out.push_back(sim::light_section_change{
                .pos = sim::chunk_pos{entry.pos.x, entry.pos.z},
                .section_y = entry.section_y,
            });
        }
        return out;
    }

    auto take_block_edits() -> std::vector<sim::block_change> override {
        std::vector<sim::block_change> out{};
        if (sim_world_ == services::sim::sim_world{} ||
            sim_provider().table().take_block_edits == nullptr) {
            return out;
        }
        auto batch{sim_provider().take_block_edits(sim_world_)};
        if (!batch) {
            log_world.debug(
                "failed to drain the block edits: {}",
                sim_failure("take_block_edits",
                            static_cast<std::uint32_t>(batch.error()))
                    .message);
            return out;
        }
        if (batch->struct_size != REFRAIN_SERVICES_SIM_BLOCK_EDIT_BATCH_SIZE) {
            log_world.debug(
                "refrain:sim block edit batch has layout size {}, expected {}",
                batch->struct_size, REFRAIN_SERVICES_SIM_BLOCK_EDIT_BATCH_SIZE);
            return out;
        }
        if (batch->entries.data == nullptr && batch->entries.len != 0) {
            log_world.debug(
                "refrain:sim block edit batch carries entries without a "
                "backing slice");
            return out;
        }
        out.reserve(static_cast<std::size_t>(batch->entries.len));
        for (std::uint64_t index{0}; index < batch->entries.len; ++index) {
            const auto &entry{batch->entries.data[index]};
            if (entry.struct_size != REFRAIN_CORE_BLOCK_CHANGE_SIZE) {
                log_world.debug(
                    "refrain:sim block change {} has layout size {}, expected "
                    "{}",
                    index, entry.struct_size, REFRAIN_CORE_BLOCK_CHANGE_SIZE);
                out.clear();
                return out;
            }
            out.push_back(sim::block_change{
                .pos = sim::block_pos{entry.pos.x,
                                      static_cast<std::int16_t>(entry.pos.y),
                                      entry.pos.z},
                .old_state = entry.old_state,
                .new_state = entry.new_state,
            });
        }
        return out;
    }

    auto read_gameplay() -> result<world::gameplay_settings> override {
        if (!world_open_) {
            return std::unexpected{
                contract_error("read_gameplay", "the world is not open")};
        }
        if (world_provider().table().read_gameplay == nullptr) {
            return std::unexpected{contract_error(
                "read_gameplay",
                "the provider does not implement the gameplay projection")};
        }
        auto settings{world_provider().read_gameplay()};
        if (!settings) {
            return std::unexpected{world_failure(
                "read_gameplay", static_cast<std::uint32_t>(settings.error()))};
        }
        return world::gameplay_settings{
            .game_mode = settings->game_mode,
            .hardcore = settings->hardcore != 0,
            .difficulty = settings->difficulty,
            .difficulty_locked = settings->difficulty_locked != 0,
        };
    }

    auto write_gameplay(const world::gameplay_settings &settings)
        -> status override {
        if (!world_open_) {
            return contract_status("write_gameplay", "the world is not open");
        }
        if (world_provider().table().write_gameplay == nullptr) {
            return contract_status(
                "write_gameplay",
                "the provider does not implement the gameplay projection");
        }
        auto abi_settings{services::world::make_gameplay_settings()};
        abi_settings.game_mode = settings.game_mode;
        abi_settings.hardcore = settings.hardcore ? 1 : 0;
        abi_settings.difficulty = settings.difficulty;
        abi_settings.difficulty_locked = settings.difficulty_locked ? 1 : 0;
        auto written{world_provider().write_gameplay(abi_settings)};
        if (!written) {
            return provider_failure(
                "write_gameplay", static_cast<std::uint32_t>(written.error()));
        }
        return status_ok();
    }

    auto fill_spawn_area(const world_bootstrap_config &config,
                         world::chunk_pos center)
        -> result<std::size_t> override {
        return generate_spawn_area(*this, config, center);
    }

    auto spawn_resolution_pending() -> result<bool> override {
        if (!world_open_) {
            return std::unexpected{contract_error("spawn_resolution_pending",
                                                  "the world is not open")};
        }
        if (world_provider().table().spawn_resolution_pending == nullptr) {
            return std::unexpected{contract_error(
                "spawn_resolution_pending",
                "the provider does not implement spawn persistence")};
        }
        auto pending{world_provider().spawn_resolution_pending()};
        if (!pending) {
            return std::unexpected{
                world_failure("spawn_resolution_pending",
                              static_cast<std::uint32_t>(pending.error()))};
        }
        return *pending;
    }

    auto set_spawn_resolution_pending(bool pending) -> status override {
        if (!world_open_) {
            return contract_status("set_spawn_resolution_pending",
                                   "the world is not open");
        }
        if (world_provider().table().set_spawn_resolution_pending == nullptr) {
            return contract_status(
                "set_spawn_resolution_pending",
                "the provider does not implement spawn persistence");
        }
        auto marked{world_provider().set_spawn_resolution_pending(pending)};
        if (!marked) {
            return provider_failure("set_spawn_resolution_pending",
                                    static_cast<std::uint32_t>(marked.error()));
        }
        return status_ok();
    }

    auto stored_spawn_free(const sim::block_pos &pos)
        -> result<std::optional<bool>> override {
        if (!world_open_) {
            return std::unexpected{
                contract_error("stored_spawn_free", "the world is not open")};
        }
        if (world_provider().table().stored_spawn_free == nullptr) {
            return std::unexpected{contract_error(
                "stored_spawn_free",
                "the provider does not implement stored-column checks")};
        }
        auto abi_pos{to_core_block_pos(pos)};
        auto check{world_provider().stored_spawn_free(abi_pos)};
        if (!check) {
            return std::unexpected{
                world_failure("stored_spawn_free",
                              static_cast<std::uint32_t>(check.error()))};
        }
        if (check->stored == 0) {
            return std::optional<bool>{};
        }
        return std::optional<bool>{check->free != 0};
    }

    auto locate_surface_spawn(const sim::chunk_pos &center,
                              std::int32_t chunk_radius)
        -> result<std::optional<sim::world::surface_spawn>> override {
        if (!world_open_) {
            return std::unexpected{contract_error("locate_surface_spawn",
                                                  "the world is not open")};
        }
        if (world_provider().table().locate_surface_spawn == nullptr) {
            return std::unexpected{contract_error(
                "locate_surface_spawn",
                "the provider does not implement surface spawn search")};
        }
        auto abi_center{to_core_chunk_pos(center)};
        auto located{
            world_provider().locate_surface_spawn(abi_center, chunk_radius)};
        if (!located) {
            return std::unexpected{
                world_failure("locate_surface_spawn",
                              static_cast<std::uint32_t>(located.error()))};
        }
        if (located->found == 0) {
            return std::optional<sim::world::surface_spawn>{};
        }
        return std::optional<sim::world::surface_spawn>{
            sim::world::surface_spawn{
                .x = located->x,
                .y = located->y,
                .z = located->z,
            }};
    }

    auto write_spawn(std::int32_t x, std::int32_t y, std::int32_t z)
        -> status override {
        if (!world_open_) {
            return contract_status("write_spawn", "the world is not open");
        }
        if (world_provider().table().write_spawn == nullptr) {
            return contract_status(
                "write_spawn",
                "the provider does not implement spawn persistence");
        }
        auto written{world_provider().write_spawn(x, y, z)};
        if (!written) {
            return provider_failure(
                "write_spawn", static_cast<std::uint32_t>(written.error()));
        }
        return status_ok();
    }

    auto write_resolved_spawn(std::int32_t x, std::int32_t y, std::int32_t z)
        -> status override {
        if (!world_open_) {
            return contract_status("write_resolved_spawn",
                                   "the world is not open");
        }
        if (world_provider().table().write_resolved_spawn == nullptr) {
            return contract_status(
                "write_resolved_spawn",
                "the provider does not implement spawn persistence");
        }
        auto written{world_provider().write_resolved_spawn(x, y, z)};
        if (!written) {
            return provider_failure(
                "write_resolved_spawn",
                static_cast<std::uint32_t>(written.error()));
        }
        return status_ok();
    }

  private:
    [[nodiscard]] auto sim_provider() const -> services::sim::provider {
        return {*handles_.sim, handles_.sim_self};
    }

    [[nodiscard]] auto world_provider() const -> services::world::provider {
        return {*handles_.world, handles_.world_self};
    }

    [[nodiscard]] auto storage_provider() const -> services::storage::provider {
        return {*handles_.storage, handles_.storage_self};
    }

    [[nodiscard]] static auto
    make_sim_config(const services::storage::storage_handle &storage)
        -> services::sim::sim_config {
        auto config{services::sim::make_sim_config()};
        config.storage = storage;
        config.seed = 0;
        return config;
    }

    [[nodiscard]] static auto
    make_world_config(const services::storage::storage_handle &storage,
                      const services::sim::sim_aggregate &aggregate)
        -> services::world::world_config {
        auto config{services::world::make_world_config()};
        config.storage = storage;
        config.seed = 0;
        config.aggregate = aggregate;
        return config;
    }

    /// Ask the selected simulation provider to name its live aggregate. A
    /// provider without the optional slot, or one whose call fails, yields an
    /// empty reference: a world provider that needs an aggregate then refuses
    /// the open instead of running a second world over the same store.
    [[nodiscard]] auto borrow_sim_aggregate() noexcept
        -> services::sim::sim_aggregate {
        if (!offers_aggregate_slot()) {
            return {};
        }
        auto acquired{sim_provider().acquire_aggregate(sim_world_)};
        if (!acquired ||
            acquired->struct_size != REFRAIN_SERVICES_SIM_SIM_AGGREGATE_SIZE) {
            return {};
        }
        return *acquired;
    }

    [[nodiscard]] auto offers_aggregate_slot() const noexcept -> bool {
        return handles_.sim != nullptr &&
               handles_.sim->struct_size >= REFRAIN_SERVICES_SIM_VTABLE_SIZE &&
               handles_.sim->acquire_aggregate != nullptr;
    }

    [[nodiscard]] static auto make_storage_config(std::string_view path)
        -> services::storage::world_open_config {
        auto config{services::storage::make_world_open_config()};
        config.world_path = abi::to_borrowed(path);
        config.gamepack_id = abi::to_borrowed("refrain");
        config.flags = 0;
        return config;
    }

    static void on_sim_event(void *userdata, std::uint64_t event_type,
                             void *payload, std::uint64_t size) noexcept {
        if (userdata == nullptr) {
            return;
        }
        static_cast<contract_world_port *>(userdata)->receive_event(
            event_type, payload, size);
    }

    /// Translate one provider event payload into the generated C++ event and
    /// publish it on the port-owned bus. Listener exceptions are already
    /// logged by the bus and must not unwind into the provider's call.
    void receive_event(std::uint64_t event_type, void *payload,
                       std::uint64_t size) noexcept {
        if (payload == nullptr) {
            return;
        }
        const auto publish = [this](const auto &event) noexcept {
            // cleanup-only: the typed bus already logged the failing listener
            // and the provider callback must not unwind.
            try {
                event_bus_.publish(event);
            } catch (...) {
            }
        };
        if (event_type == services::sim::tick_event_type) {
            if (size != REFRAIN_SERVICES_SIM_EVENT_TICK_EVENT_SIZE) {
                return;
            }
            const auto *raw{
                static_cast<const refrain_services_sim_tick_event *>(payload)};
            publish(services::sim::tick_event{.tick = raw->tick});
            return;
        }
        if (event_type == services::sim::block_changed_type) {
            if (size != REFRAIN_SERVICES_SIM_EVENT_BLOCK_CHANGED_SIZE) {
                return;
            }
            const auto *raw{
                static_cast<const refrain_services_sim_block_changed *>(
                    payload)};
            publish(services::sim::block_changed{
                .x = raw->x,
                .y = raw->y,
                .z = raw->z,
                .old_state = raw->old_state,
                .new_state = raw->new_state,
            });
            return;
        }
        if (event_type == services::sim::entity_spawned_type) {
            if (size != REFRAIN_SERVICES_SIM_EVENT_ENTITY_SPAWNED_SIZE) {
                return;
            }
            const auto *raw{
                static_cast<const refrain_services_sim_entity_spawned *>(
                    payload)};
            publish(services::sim::entity_spawned{
                .id = raw->id,
                .type = abi::as_string_view(raw->type),
                .x = raw->x,
                .y = raw->y,
                .z = raw->z,
            });
            return;
        }
        if (event_type == services::sim::entity_removed_type) {
            if (size != REFRAIN_SERVICES_SIM_EVENT_ENTITY_REMOVED_SIZE) {
                return;
            }
            const auto *raw{
                static_cast<const refrain_services_sim_entity_removed *>(
                    payload)};
            publish(services::sim::entity_removed{.id = raw->id});
        }
    }

    server_service_handles handles_{};
    services::sim::sim_world sim_world_{};
    core::storage_world storage_world_{};
    bool world_open_{false};
    bool opened_{false};
    /// One line per skipped compression setting: the first call names the
    /// setting, later calls stay silent.
    bool zstd_level_skip_reported_{false};
    bool zstd_policy_skip_reported_{false};
    bool item_table_skip_reported_{false};
    bool item_rules_available_{false};
    bool event_listener_available_{false};
    sim::item_table item_table_{};
    core::events::bus event_bus_{};
    std::map<sim::chunk_pos, sim::chunk> chunk_cache_{};
};

} // namespace

namespace detail {

auto make_contract_world_port(const server_service_handles &services)
    -> std::unique_ptr<world_port> {
    return std::make_unique<contract_world_port>(services);
}

} // namespace detail

} // namespace refrain::server
