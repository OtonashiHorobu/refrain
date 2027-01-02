// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// GENERATED FILE - DO NOT EDIT.
// Source of truth: RSC/RIDL schemas (schema/, sdk/idl/).
// Regenerate with: refrain-tools schema gen
// Schema format: v1
// Schema hash: 8d1fec304c2c9a5d

#ifndef REFRAIN_GENERATED_CPP_REFRAIN_CONTRACTS_SERVICES_STORAGE_HPP
#define REFRAIN_GENERATED_CPP_REFRAIN_CONTRACTS_SERVICES_STORAGE_HPP

#include <refrain/contracts/services/storage_abi.h>
#include <refrain/contracts/abi.hpp>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <refrain/contracts/core.hpp>
#include <refrain/contracts/host/core.hpp>
#include <refrain/core/error.hpp>
#include <refrain/error.hpp>
#include <refrain/core/error_domain.hpp>
#include <refrain/core/schedule.hpp>

namespace refrain::services::storage {

enum class storage_error : std::uint32_t { // enum 'storage_error'
    open_failed = 1,
    not_found = 2,
    corrupt_data = 3,
    io_error = 4,
    version_mismatch = 5,
    read_only = 6,
    already_open = 7,
};

inline constexpr ::refrain::core::error_domain<storage_error, 7, 6> storage_error_domain{
    16U, {
        {storage_error::open_failed, "storage_error::open_failed"},
        {storage_error::not_found, "storage_error::not_found"},
        {storage_error::corrupt_data, "storage_error::corrupt_data"},
        {storage_error::io_error, "storage_error::io_error"},
        {storage_error::version_mismatch, "storage_error::version_mismatch"},
        {storage_error::read_only, "storage_error::read_only"},
        {storage_error::already_open, "storage_error::already_open"},
    }, storage_error::open_failed, {
        {::refrain::error_code::unknown, static_cast<::refrain_status>(storage_error::open_failed)},
        {::refrain::error_code::parse_error, static_cast<::refrain_status>(storage_error::corrupt_data)},
        {::refrain::error_code::already_exists, static_cast<::refrain_status>(storage_error::already_open)},
        {::refrain::error_code::not_found, static_cast<::refrain_status>(storage_error::not_found)},
        {::refrain::error_code::io_error, static_cast<::refrain_status>(storage_error::io_error)},
        {::refrain::error_code::version_mismatch, static_cast<::refrain_status>(storage_error::version_mismatch)},
    }
};
[[nodiscard]] constexpr auto operator==(const ::refrain::error &failure, storage_error value) noexcept -> bool {
    return failure.code == storage_error_domain.code(value);
}
[[nodiscard]] constexpr auto operator==(storage_error value, const ::refrain::error &failure) noexcept -> bool {
    return failure == value;
}

using world_open_config = ::refrain_services_storage_world_open_config;
/// Zero-initialized `world_open_config` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_world_open_config() noexcept -> world_open_config {
    world_open_config value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// An opened store, as handed from the runtime to the providers that use it.
/// 
/// The runtime opens one store per level directory and passes this handle to
/// the world and sim providers, so a fully composed provider set shares a
/// single open store instead of each provider opening the directory itself.
using storage_handle = ::refrain_services_storage_storage_handle;
/// Zero-initialized `storage_handle` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_storage_handle() noexcept -> storage_handle {
    storage_handle value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
using chunk_key = ::refrain_services_storage_chunk_key;
/// Zero-initialized `chunk_key` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_chunk_key() noexcept -> chunk_key {
    chunk_key value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
using chunk_read_result = ::refrain_services_storage_chunk_read_result;
/// Zero-initialized `chunk_read_result` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_chunk_read_result() noexcept -> chunk_read_result {
    chunk_read_result value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// The provider's in-process store object, reached through the contract.
/// 
/// A provider that runs the runtime's storage type in this process answers
/// `resolve_store` for its own open handles; a provider whose store is not an
/// in-process object leaves the `resolve_store` slot empty, and every
/// consumer marshals chunks through `read_chunk`/`write_chunk` instead.
using in_process_store = ::refrain_services_storage_in_process_store;
/// Zero-initialized `in_process_store` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_in_process_store() noexcept -> in_process_store {
    in_process_store value{};
    ::refrain::contracts::init_struct(value);
    return value;
}
/// What the provider declares about in-process reachability of its state.
using storage_capabilities = ::refrain_services_storage_storage_capabilities;
/// Zero-initialized `storage_capabilities` with the mandatory `struct_size` set; fill the fields before passing it across the ABI.
[[nodiscard]] inline auto make_storage_capabilities() noexcept -> storage_capabilities {
    storage_capabilities value{};
    ::refrain::contracts::init_struct(value);
    return value;
}

static_assert(sizeof(world_open_config) == 48);
static_assert(alignof(world_open_config) == 8);
static_assert(offsetof(world_open_config, struct_size) == 0);
static_assert(offsetof(world_open_config, world_path) == 8);
static_assert(offsetof(world_open_config, gamepack_id) == 24);
static_assert(offsetof(world_open_config, flags) == 40);
static_assert(sizeof(storage_handle) == 56);
static_assert(alignof(storage_handle) == 8);
static_assert(offsetof(storage_handle, struct_size) == 0);
static_assert(offsetof(storage_handle, world) == 8);
static_assert(offsetof(storage_handle, owner) == 16);
static_assert(offsetof(storage_handle, store_token) == 48);
static_assert(sizeof(chunk_key) == 20);
static_assert(alignof(chunk_key) == 4);
static_assert(offsetof(chunk_key, struct_size) == 0);
static_assert(offsetof(chunk_key, pos) == 4);
static_assert(offsetof(chunk_key, format_version) == 16);
static_assert(sizeof(chunk_read_result) == 24);
static_assert(alignof(chunk_read_result) == 8);
static_assert(offsetof(chunk_read_result, struct_size) == 0);
static_assert(offsetof(chunk_read_result, bytes_read) == 4);
static_assert(offsetof(chunk_read_result, format_version) == 8);
static_assert(offsetof(chunk_read_result, record_version) == 16);
static_assert(sizeof(in_process_store) == 24);
static_assert(alignof(in_process_store) == 8);
static_assert(offsetof(in_process_store, struct_size) == 0);
static_assert(offsetof(in_process_store, store) == 8);
static_assert(offsetof(in_process_store, layout) == 16);
static_assert(sizeof(storage_capabilities) == 8);
static_assert(alignof(storage_capabilities) == 4);
static_assert(offsetof(storage_capabilities, struct_size) == 0);
static_assert(offsetof(storage_capabilities, in_process_store) == 4);

inline constexpr std::string_view service_id = "refrain:storage";
inline constexpr std::uint32_t abi_major = 2;
inline constexpr std::uint32_t abi_minor = 1;
inline constexpr std::uint32_t abi_patch = 0;
inline constexpr ::refrain::contracts::side_kind side = ::refrain::contracts::side_kind::server;
inline constexpr ::refrain::contracts::thread_kind thread = ::refrain::contracts::thread_kind::io;
inline constexpr ::refrain::contracts::composition_kind composition = ::refrain::contracts::composition_kind::exclusive;
inline constexpr std::string_view scope = "global";
inline constexpr bool isolatable = true;
inline constexpr std::string_view capabilities = "transactions,compaction,anvil-import,anvil-export,restart-required";
inline constexpr std::string_view required_services = "refrain:core>=1.0.0";
inline constexpr std::string_view service_ids[] = {"refrain:storage"};

/// Type-safe wrapper around `refrain_services_storage_vtable`. The provider (host) owns the table and `self`; this class is a borrowed call surface.
class provider final {
  public:
    provider(const ::refrain_services_storage_vtable &table, void *self) noexcept
        : table_{&table}, self_{self} {}

    provider(const provider &) = delete;
    auto operator=(const provider &) -> provider & = delete;

    [[nodiscard]] auto table() const noexcept
        -> const ::refrain_services_storage_vtable & {
        return *table_;
    }

    [[nodiscard]] auto self() const noexcept -> void * {
        return self_;
    }

    /// Open (or create) a world store. The returned handle is owned by the
    /// caller and released with close_world. A level directory is opened at
    /// most once per process: opening it again while a handle is open fails
    /// with `already_open` rather than opening a second store over the same
    /// files.
    [[nodiscard]] auto open_world(const ::refrain::services::storage::world_open_config &config) const -> ::refrain::result<::refrain::services::storage::storage_handle> {
        const auto abi_config = ::refrain::contracts::with_struct_size(config);
        ::refrain_services_storage_storage_handle value{};
        ::refrain::contracts::init_struct(value);
        if (const auto code = table_->open_world(self_, &abi_config, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::storage::storage_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return value;
    }

    [[nodiscard]] auto close_world(::refrain::core::storage_world world) const -> ::refrain::result<void> {
        if (const auto code = table_->close_world(self_, world.raw()); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::storage::storage_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Read one chunk record into a caller provided buffer. The buffer's
    /// word_count is updated to the actual size.
    [[nodiscard]] auto read_chunk(::refrain::core::storage_world world, const ::refrain::services::storage::chunk_key &key, ::refrain::core::chunk_buffer &buffer) const -> ::refrain::result<::refrain::services::storage::chunk_read_result> {
        const auto abi_key = ::refrain::contracts::with_struct_size(key);
        ::refrain::contracts::init_struct(buffer);
        ::refrain_services_storage_chunk_read_result value{};
        ::refrain::contracts::init_struct(value);
        if (const auto code = table_->read_chunk(self_, world.raw(), &abi_key, &buffer, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::storage::storage_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return value;
    }

    /// Write one chunk record; the payload is borrowed for the duration of
    /// the call (the provider copies before returning).
    [[nodiscard]] auto write_chunk(::refrain::core::storage_world world, const ::refrain::services::storage::chunk_key &key, std::span<const std::uint8_t> payload) const -> ::refrain::result<void> {
        const auto abi_key = ::refrain::contracts::with_struct_size(key);
        if (const auto code = table_->write_chunk(self_, world.raw(), &abi_key, ::refrain::contracts::to_borrowed(payload)); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::storage::storage_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// Flush pending writes (group commit). Called at tick boundaries.
    [[nodiscard]] auto sync(::refrain::core::storage_world world) const -> ::refrain::result<void> {
        if (const auto code = table_->sync(self_, world.raw()); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::storage::storage_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    [[nodiscard]] auto is_open(::refrain::core::storage_world world) const -> bool {
        return (table_->is_open(self_, world.raw()) != 0);
    }

    /// Optional. Write one chunk record at an explicit zstd level in [1, 19]
    /// for adaptive snapshot writes. A provider that does not expose a level
    /// choice leaves the slot empty, and the caller falls back to
    /// `write_chunk`.
    [[nodiscard]] auto write_chunk_level(::refrain::core::storage_world world, const ::refrain::services::storage::chunk_key &key, std::span<const std::uint8_t> payload, std::int32_t zstd_level) const -> ::refrain::result<void> {
        const auto abi_key = ::refrain::contracts::with_struct_size(key);
        if (const auto code = table_->write_chunk_level(self_, world.raw(), &abi_key, ::refrain::contracts::to_borrowed(payload), zstd_level); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::storage::storage_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return {};
    }

    /// What the provider declares about in-process reachability of its
    /// stores. Consumers ask the provider instead of inferring it from the
    /// provider id; the answer is stable for the provider's lifetime.
    [[nodiscard]] auto capabilities() const -> ::refrain::result<::refrain::services::storage::storage_capabilities> {
        ::refrain_services_storage_storage_capabilities value{};
        ::refrain::contracts::init_struct(value);
        if (const auto code = table_->capabilities(self_, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::storage::storage_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return value;
    }

    /// Optional. Resolve the provider's own open handle to its in-process
    /// store. The provider validates the handle against its own instance,
    /// the live open, and the minted token: a closed handle, a foreign
    /// instance, or a mismatched token fails with `not_found` rather than
    /// naming any store. A provider whose store is not an in-process object
    /// leaves this slot empty.
    [[nodiscard]] auto resolve_store(const ::refrain::services::storage::storage_handle &handle) const -> ::refrain::result<::refrain::services::storage::in_process_store> {
        const auto abi_handle = ::refrain::contracts::with_struct_size(handle);
        ::refrain_services_storage_in_process_store value{};
        ::refrain::contracts::init_struct(value);
        if (const auto code = table_->resolve_store(self_, &abi_handle, &value); code != REFRAIN_STATUS_OK) {
            auto failure = ::refrain::services::storage::storage_error_domain.from_status(code);
            return std::unexpected{failure};
        }
        return value;
    }

  private:
    const ::refrain_services_storage_vtable *table_;
    void *self_;
};

inline constexpr std::array<::refrain::core::schedule::task_descriptor, 0>
    schedule_tasks{};

} // namespace refrain::services::storage

#endif // REFRAIN_GENERATED_CPP_REFRAIN_CONTRACTS_SERVICES_STORAGE_HPP
