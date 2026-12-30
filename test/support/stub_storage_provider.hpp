// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// A second, independent implementation of the `refrain:storage` contract.
//
// The stub lets a test put a real store behind a provider of its own making
// instead of reaching into the first-party storage provider: every call goes
// through the generated vtable, so the contract is what is under test, not the
// first-party code. The store is a real `world_store`, and chunk reads and
// writes carry an encoded chunk payload as the contract requires.
//
// The level, region and scheduling calls are deliberately left empty. A
// consumer that needs them must ask for them and be refused, so the stub also
// shows that a provider is accepted or rejected by what it declares through
// the contract, never by an identifier a caller recognises.

#pragma once

#include <refrain/contracts/abi.hpp>
#include <refrain/contracts/services/storage.hpp>
#include <refrain/core/error.hpp>
#include <refrain/host/abi_bridge.hpp>
#include <refrain/world/chunk_codec.hpp>
#include <refrain/world/model.hpp>
#include <refrain/world/store.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <utility>
#include <vector>

namespace refrain::test_support {

namespace abi = refrain::host::abi;

/// One live in-process store behind a contract handle, owned by the stub.
class stub_storage_provider final {
  public:
    /// The store layout the stub declares: 1 names the runtime `world_store`
    /// layout the `refrain:storage` contract describes.
    static constexpr std::uint32_t store_layout_world_store{1};

    /// Wraps `store` and refuses any open naming a different level directory,
    /// so the stub behaves like a provider that owns one directory: a caller
    /// cannot reach it by naming some other path.
    explicit stub_storage_provider(refrain::world::world_store store)
        : store_{
              std::make_shared<refrain::world::world_store>(std::move(store))},
          root_{store_->root()} {
        table_ = refrain_services_storage_vtable{};
        table_.struct_size = REFRAIN_SERVICES_STORAGE_VTABLE_SIZE;
        table_.abi_major = REFRAIN_SERVICES_STORAGE_ABI_MAJOR;
        table_.abi_minor = REFRAIN_SERVICES_STORAGE_ABI_MINOR;
        table_.abi_patch = REFRAIN_SERVICES_STORAGE_ABI_PATCH;
        table_.open_world = &stub_open_world;
        table_.close_world = &stub_close_world;
        table_.read_chunk = &stub_read_chunk;
        table_.write_chunk = &stub_write_chunk;
        table_.sync = &stub_sync;
        table_.is_open = &stub_is_open;
        table_.capabilities = &stub_capabilities;
        table_.resolve_store = &stub_resolve_store;
    }

    stub_storage_provider(const stub_storage_provider &) = delete;
    auto operator=(const stub_storage_provider &)
        -> stub_storage_provider & = delete;

    /// The contract table of this provider instance.
    [[nodiscard]] auto table() const noexcept
        -> const refrain_services_storage_vtable * {
        return &table_;
    }

    /// Open the store by calling through the table with the path the stub
    /// owns, so a test drives the contract rather than the C++ object.
    [[nodiscard]] auto open() noexcept
        -> refrain::result<refrain_services_storage_storage_handle> {
        return open_at(root_);
    }

    /// Ask the stub, through the contract, to open `path`. A path the stub does
    /// not own is refused by the provider itself.
    [[nodiscard]] auto open_at(std::string_view path) noexcept
        -> refrain::result<refrain_services_storage_storage_handle> {
        auto config{refrain::services::storage::make_world_open_config()};
        config.world_path = abi::to_borrowed(path);
        refrain_services_storage_storage_handle value{};
        if (const auto code{table_.open_world(this, &config, &value)};
            code != REFRAIN_STATUS_OK) {
            return std::unexpected{refrain::make_error(
                refrain::error_code::io_error, "stub storage open failed")};
        }
        return value;
    }

    /// Release `world` through the table.
    [[nodiscard]] auto close(std::uint64_t world) noexcept -> refrain::status {
        if (const auto code{table_.close_world(this, world)};
            code != REFRAIN_STATUS_OK) {
            return std::unexpected{refrain::make_error(
                refrain::error_code::io_error, "stub storage close failed")};
        }
        return {};
    }

    /// The handle minted by the most recent successful `open_world`.
    [[nodiscard]] auto handle() const noexcept
        -> refrain_services_storage_storage_handle {
        return minted_;
    }

    [[nodiscard]] auto world() const noexcept
        -> refrain_core_handle_storage_world {
        return world_token_;
    }

    /// The level directory the stub owns, as it reported it to the store.
    [[nodiscard]] auto root() const -> const std::string & { return root_; }

    [[nodiscard]] auto opens() const noexcept -> int { return opens_; }

    [[nodiscard]] auto closes() const noexcept -> int { return closes_; }

    /// How often a caller asked this stub what it declares. A capability probe
    /// is a read, so the count only proves the contract route was taken.
    [[nodiscard]] auto capability_queries() const noexcept -> int {
        return capability_queries_;
    }

    /// How often a caller resolved a handle through `resolve_store`.
    [[nodiscard]] auto store_resolutions() const noexcept -> int {
        return store_resolutions_;
    }

    /// The last `resolve_store` argument that reached the stub. A test can show
    /// that a forged handle arrived at the provider, which is what refuses it.
    [[nodiscard]] auto last_resolved_token() const noexcept -> std::uint64_t {
        return last_resolved_token_;
    }

    /// Drop the store while the handle stays minted, so a test can show that a
    /// provider which no longer answers is refused rather than trusted.
    void forget_store() noexcept { store_.reset(); }

    /// Ask the stub, through the contract, whether `world` is open right now.
    [[nodiscard]] auto is_open(std::uint64_t world) noexcept -> bool {
        return table_.is_open(this, world) != 0U;
    }

    /// Name the in-process object behind `handle` through the contract. The
    /// stub's own validation decides, so a test can show that a closed or
    /// forged handle resolves to nothing rather than to a stale store.
    [[nodiscard]] auto
    resolve(const refrain_services_storage_storage_handle &handle) noexcept
        -> refrain::result<refrain_services_storage_in_process_store> {
        refrain_services_storage_in_process_store value{};
        if (const auto code{table_.resolve_store(this, &handle, &value)};
            code != REFRAIN_STATUS_OK) {
            return std::unexpected{refrain::make_error(
                refrain::error_code::io_error, "stub storage resolve failed")};
        }
        return value;
    }

  private:
    static auto stub_open_world(
        void *self, const refrain_services_storage_world_open_config *config,
        refrain_services_storage_storage_handle *out) -> refrain_status {
        auto *owner{static_cast<stub_storage_provider *>(self)};
        if (owner == nullptr || config == nullptr || out == nullptr ||
            config->struct_size !=
                REFRAIN_SERVICES_STORAGE_WORLD_OPEN_CONFIG_SIZE ||
            owner->store_ == nullptr) {
            return REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_OPEN_FAILED;
        }
        // The stub owns exactly one level directory: a caller naming another
        // path gets its own answer, not a reference to this store.
        if (abi::to_view(config->world_path) != owner->root_) {
            return REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_NOT_FOUND;
        }
        // One open per directory, as the contract requires.
        if (owner->open_) {
            return REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_ALREADY_OPEN;
        }
        ++owner->opens_;
        owner->open_ = true;
        refrain_services_storage_storage_handle value{};
        refrain::contracts::init_struct(value);
        value.world = owner->world_token_;
        value.store_token = owner->store_token_;
        value.owner.struct_size = REFRAIN_HOST_CORE_PROVIDER_REF_SIZE;
        value.owner.vtable =
            const_cast<void *>(static_cast<const void *>(&owner->table_));
        value.owner.self = owner;
        value.owner.abi_major = REFRAIN_SERVICES_STORAGE_ABI_MAJOR;
        value.owner.reserved = 0;
        owner->minted_ = value;
        *out = value;
        return REFRAIN_STATUS_OK;
    }

    static auto stub_close_world(void *self,
                                 refrain_core_handle_storage_world world)
        -> refrain_status {
        auto *owner{static_cast<stub_storage_provider *>(self)};
        if (owner == nullptr) {
            return REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_OPEN_FAILED;
        }
        if (!owner->open_ || world != owner->world_token_ ||
            owner->store_ == nullptr) {
            return REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_NOT_FOUND;
        }
        ++owner->closes_;
        owner->open_ = false;
        // A later open is a different open, so it carries a different nonce and
        // every handle from this one stops resolving.
        ++owner->store_token_;
        return REFRAIN_STATUS_OK;
    }

    static auto stub_read_chunk(void *self, refrain_core_handle_storage_world,
                                const refrain_services_storage_chunk_key *key,
                                refrain_core_chunk_buffer *buffer,
                                refrain_services_storage_chunk_read_result *out)
        -> refrain_status {
        auto *owner{static_cast<stub_storage_provider *>(self)};
        if (owner == nullptr || key == nullptr || buffer == nullptr ||
            out == nullptr) {
            return REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_IO_ERROR;
        }
        auto *live{owner->store_.get()};
        if (live == nullptr) {
            return REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_NOT_FOUND;
        }
        auto chunk{live->read_chunk(
            refrain::world::chunk_pos{key->pos.x, key->pos.z})};
        if (!chunk) {
            return REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_NOT_FOUND;
        }
        auto payload{refrain::world::encode_chunk(
            *chunk, nullptr, true,
            refrain::world::chunk_palette_mode::inline_keys)};
        if (!payload) {
            return REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_IO_ERROR;
        }
        owner->read_buffer_ = std::move(*payload);
        buffer->pos = key->pos;
        buffer->generation = 0;
        buffer->word_count =
            static_cast<std::uint32_t>(owner->read_buffer_.size() / 8U);
        buffer->data = abi::to_bytes(std::span<const std::uint8_t>{
            reinterpret_cast<const std::uint8_t *>(owner->read_buffer_.data()),
            owner->read_buffer_.size()});
        refrain::contracts::init_struct(*out);
        out->bytes_read =
            static_cast<std::uint32_t>(owner->read_buffer_.size());
        out->format_version = key->format_version;
        out->record_version = 0;
        return REFRAIN_STATUS_OK;
    }

    static auto stub_write_chunk(void *self, refrain_core_handle_storage_world,
                                 const refrain_services_storage_chunk_key *key,
                                 refrain_bytes payload) -> refrain_status {
        auto *owner{static_cast<stub_storage_provider *>(self)};
        if (owner == nullptr || key == nullptr) {
            return REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_IO_ERROR;
        }
        auto *live{owner->store_.get()};
        if (live == nullptr) {
            return REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_NOT_FOUND;
        }
        const auto bytes{abi::to_span(payload)};
        auto chunk{refrain::world::decode_chunk(
            {reinterpret_cast<const std::byte *>(bytes.data()), bytes.size()})};
        if (!chunk) {
            return REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_CORRUPT_DATA;
        }
        auto written{live->write_chunk(
            refrain::world::chunk_pos{key->pos.x, key->pos.z}, *chunk)};
        return written ? REFRAIN_STATUS_OK
                       : REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_IO_ERROR;
    }

    static auto stub_sync(void *self, refrain_core_handle_storage_world)
        -> refrain_status {
        auto *owner{static_cast<stub_storage_provider *>(self)};
        if (owner == nullptr) {
            return REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_IO_ERROR;
        }
        auto *live{owner->store_.get()};
        if (live == nullptr) {
            return REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_NOT_FOUND;
        }
        auto committed{live->commit()};
        return committed ? REFRAIN_STATUS_OK
                         : REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_IO_ERROR;
    }

    static auto stub_is_open(void *self,
                             refrain_core_handle_storage_world world)
        -> std::uint8_t {
        auto *owner{static_cast<stub_storage_provider *>(self)};
        // The open flag is the state the caller asked about: after
        // `close_world` the store object may still be held for a later open,
        // so only a live open with a matching token reports as open.
        return owner != nullptr && owner->open_ && owner->store_ != nullptr &&
                       world == owner->world_token_
                   ? 1U
                   : 0U;
    }

    static auto
    stub_capabilities(void *self,
                      refrain_services_storage_storage_capabilities *out)
        -> refrain_status {
        auto *owner{static_cast<stub_storage_provider *>(self)};
        if (owner == nullptr || out == nullptr) {
            return REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_IO_ERROR;
        }
        ++owner->capability_queries_;
        refrain::contracts::init_struct(*out);
        // The stub keeps its store in this process, so it declares the same
        // capability the first-party provider does, by answering the call and
        // not because a caller recognised an identifier.
        out->in_process_store = owner->store_ != nullptr ? 1U : 0U;
        return REFRAIN_STATUS_OK;
    }

    static auto stub_resolve_store(
        void *self, const refrain_services_storage_storage_handle *handle,
        refrain_services_storage_in_process_store *out) -> refrain_status {
        auto *owner{static_cast<stub_storage_provider *>(self)};
        if (owner == nullptr || out == nullptr) {
            return REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_IO_ERROR;
        }
        ++owner->store_resolutions_;
        owner->last_resolved_token_ =
            handle == nullptr ? 0U : handle->store_token;
        // The stub validates its own handle: a forged world identifier or
        // nonce names no store, which is the obligation the contract places on
        // the provider rather than on the caller. The open flag is checked for
        // the same reason: a closed world names no store even while the stub
        // still holds the object it was opened with.
        if (handle == nullptr || !owner->open_ || owner->store_ == nullptr ||
            handle->struct_size !=
                REFRAIN_SERVICES_STORAGE_STORAGE_HANDLE_SIZE ||
            handle->owner.struct_size < REFRAIN_HOST_CORE_PROVIDER_REF_SIZE ||
            handle->owner.abi_major != REFRAIN_SERVICES_STORAGE_ABI_MAJOR ||
            handle->world != owner->world_token_ ||
            handle->store_token != owner->store_token_ ||
            handle->owner.self != owner ||
            handle->owner.vtable != static_cast<const void *>(&owner->table_)) {
            return REFRAIN_SERVICES_STORAGE_STORAGE_ERROR_NOT_FOUND;
        }
        refrain::contracts::init_struct(*out);
        out->store = owner->store_.get();
        out->layout = store_layout_world_store;
        return REFRAIN_STATUS_OK;
    }

    refrain_services_storage_vtable table_{};
    /// Held by pointer so a test can drop the store while the handle stays
    /// minted and see that the provider stops answering.
    std::shared_ptr<refrain::world::world_store> store_{};
    std::string root_{};
    bool open_{false};
    std::uint64_t world_token_{1};
    std::uint64_t store_token_{0x5753000000000001ULL};
    refrain_services_storage_storage_handle minted_{};
    std::vector<std::byte> read_buffer_{};
    int opens_{0};
    int closes_{0};
    int capability_queries_{0};
    int store_resolutions_{0};
    std::uint64_t last_resolved_token_{0};
};

} // namespace refrain::test_support
