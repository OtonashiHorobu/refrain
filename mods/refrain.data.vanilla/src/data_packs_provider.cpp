// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// `refrain:data.packs` provider implementation for the bundled mod
// `refrain.data.vanilla`. Static and bundled native builds publish the same
// generated table, keeping ownership of packs inside the provider.

#include <refrain/contracts/abi.h>
#include <refrain/contracts/abi.hpp>
#include <refrain/contracts/services/data_packs_abi.h>
#include <refrain/core/error.hpp>
#include <refrain/core/io.hpp>
#include <refrain/data/builtin_image.hpp>
#include <refrain/data/vfs.hpp>
#include <refrain/host/abi_bridge.hpp>
#if !defined(REFR_MOD_DYNAMIC_BUILD)
#include <refrain/mod/host.hpp>
#endif
#include <refrain/mod/static_mod.hpp>

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace abi = refrain::host::abi;
namespace contracts = refrain::contracts;
namespace data = refrain::data;

constexpr std::uint32_t pack_not_found{
    REFRAIN_SERVICES_DATA_PACKS_PACK_ERROR_NOT_FOUND};
constexpr std::uint32_t pack_invalid_format{
    REFRAIN_SERVICES_DATA_PACKS_PACK_ERROR_INVALID_FORMAT};
constexpr std::uint32_t pack_io_error{
    REFRAIN_SERVICES_DATA_PACKS_PACK_ERROR_IO_ERROR};
constexpr std::uint32_t pack_already_mounted{
    REFRAIN_SERVICES_DATA_PACKS_PACK_ERROR_ALREADY_MOUNTED};

/// Status rows for the codes the `refrain:data.packs` contract distinguishes;
/// anything else is a malformed pack.
constexpr abi::status_entry pack_statuses[]{
    {refrain::error_code::not_found, pack_not_found},
    {refrain::error_code::io_error, pack_io_error},
};

class provider_impl {
  public:
    explicit provider_impl(std::span<const std::byte> builtin_image) {
        // Own the builtin image bytes: the pack borrows them (RFSI v1), so
        // the storage must outlive the provider.
        builtin_image_.assign(builtin_image.begin(), builtin_image.end());
        if (!builtin_image_.empty()) {
            auto pack{
                data::open_builtin_image_pack(builtin_image_, "builtin.image")};
            if (pack) {
                static_cast<void>(mount_pack(std::move(*pack),
                                             "refrain:builtin", "1.0.0", 0));
            }
        }
    }

    provider_impl(const provider_impl &) = delete;
    auto operator=(const provider_impl &) -> provider_impl & = delete;
    provider_impl(provider_impl &&) = delete;
    auto operator=(provider_impl &&) -> provider_impl & = delete;
    ~provider_impl() = default;

    static auto mount(void *self,
                      const refrain_services_data_packs_pack_source *source,
                      refrain_services_data_packs_pack_info *out_value)
        -> std::uint32_t {
        auto *provider{static_cast<provider_impl *>(self)};
        if (provider == nullptr || source == nullptr || out_value == nullptr) {
            return pack_invalid_format;
        }
        return provider->do_mount(*source, *out_value);
    }

    static auto unmount(void *self,
                        refrain_services_data_packs_handle_pack handle)
        -> std::uint32_t {
        auto *provider{static_cast<provider_impl *>(self)};
        if (provider == nullptr) {
            return pack_invalid_format;
        }
        const auto found{provider->packs_.find(handle)};
        if (found == provider->packs_.end()) {
            return pack_not_found;
        }
        provider->packs_.erase(found);
        return REFRAIN_STATUS_OK;
    }

    static auto mounted_count(void *self) -> std::uint32_t {
        const auto *provider{static_cast<const provider_impl *>(self)};
        return provider == nullptr
                   ? 0U
                   : static_cast<std::uint32_t>(provider->packs_.size());
    }

    static auto read_resource(void *self,
                              refrain_services_data_packs_handle_pack handle,
                              refrain_str name, refrain_bytes *out_value)
        -> std::uint32_t {
        auto *provider{static_cast<provider_impl *>(self)};
        if (provider == nullptr || out_value == nullptr) {
            return pack_invalid_format;
        }
        const auto found{provider->packs_.find(handle)};
        if (found == provider->packs_.end()) {
            return pack_not_found;
        }
        auto bytes{found->second.pack->read(contracts::as_string_view(name))};
        if (!bytes) {
            return abi::to_status(bytes.error(), pack_statuses,
                                  pack_invalid_format);
        }
        // Contract: borrowed bytes stay valid until the next registry mutation.
        // Keeping one cache buffer per mount gives exactly that lifetime.
        found->second.cache = std::move(*bytes);
        *out_value = refrain_bytes{
            reinterpret_cast<const std::uint8_t *>(found->second.cache.data()),
            static_cast<std::uint64_t>(found->second.cache.size())};
        return REFRAIN_STATUS_OK;
    }

  private:
    struct mounted_pack {
        std::unique_ptr<data::pack> pack{};
        std::string id{};
        std::string version{};
        std::uint32_t pack_format{0};
        std::vector<std::byte> cache{};
    };

    [[nodiscard]] auto mount_pack(std::unique_ptr<data::pack> pack,
                                  std::string id, std::string version,
                                  std::uint32_t pack_format)
        -> std::pair<refrain_services_data_packs_handle_pack, mounted_pack *> {
        const auto handle{next_handle_++};
        auto entry{mounted_pack{.pack = std::move(pack),
                                .id = std::move(id),
                                .version = std::move(version),
                                .pack_format = pack_format}};
        const auto [position, inserted] =
            packs_.emplace(handle, std::move(entry));
        static_cast<void>(inserted);
        return {handle, &position->second};
    }

    [[nodiscard]] auto
    do_mount(const refrain_services_data_packs_pack_source &source,
             refrain_services_data_packs_pack_info &out_value)
        -> std::uint32_t {
        const auto path{contracts::as_string_view(source.path)};
        if (path.empty()) {
            return pack_invalid_format;
        }
        for (const auto &[handle, entry] : packs_) {
            static_cast<void>(handle);
            if (entry.id == path) {
                return pack_already_mounted;
            }
        }

        std::unique_ptr<data::pack> pack{};
        if (refrain::core::io::is_directory(path)) {
            auto opened{data::open_dir_pack(path, std::string{path})};
            if (!opened) {
                return abi::to_status(opened.error(), pack_statuses,
                                      pack_invalid_format);
            }
            pack = std::move(*opened);
        } else {
            // A file source is a zip/jar or a datapack archive; the factory
            // validates the container itself, so a random file fails as
            // invalid_format.
            auto zip{data::open_zip_pack(path, std::string{path})};
            if (!zip) {
                return abi::to_status(zip.error(), pack_statuses,
                                      pack_invalid_format);
            }
            pack = std::move(*zip);
        }
        if (!pack) {
            return pack_invalid_format;
        }

        auto [handle, entry] = mount_pack(std::move(pack), std::string{path},
                                          "1.0.0", source.pack_format);
        out_value = refrain_services_data_packs_pack_info{};
        contracts::init_struct(out_value);
        out_value.pack = handle;
        out_value.id = contracts::to_borrowed(entry->id);
        out_value.version = contracts::to_borrowed(entry->version);
        out_value.pack_format = entry->pack_format;
        out_value.file_count = entry->pack->file_count();
        return REFRAIN_STATUS_OK;
    }

    std::vector<std::byte> builtin_image_{};
    std::map<refrain_services_data_packs_handle_pack, mounted_pack> packs_{};
    refrain_services_data_packs_handle_pack next_handle_{1};
};

auto data_packs_vtable() -> const refrain_services_data_packs_vtable & {
    static const refrain_services_data_packs_vtable table{
        .struct_size = REFRAIN_SERVICES_DATA_PACKS_VTABLE_SIZE,
        .abi_major = REFRAIN_SERVICES_DATA_PACKS_ABI_MAJOR,
        .abi_minor = REFRAIN_SERVICES_DATA_PACKS_ABI_MINOR,
        .abi_patch = REFRAIN_SERVICES_DATA_PACKS_ABI_PATCH,
        .mount = &provider_impl::mount,
        .unmount = &provider_impl::unmount,
        .mounted_count = &provider_impl::mounted_count,
        .read_resource = &provider_impl::read_resource,
    };
    return table;
}

#if defined(REFR_MOD_DYNAMIC_BUILD)
auto apply_data(const refrain_mod_scope *scope, refrain_str) noexcept
    -> refrain_status {
    if (!scope || scope->struct_size < sizeof(*scope) ||
        scope->abi_major != REFRAIN_MOD_SCOPE_ABI_MAJOR ||
        !(scope->capabilities & REFRAIN_MOD_SCOPE_CAPABILITY_BUILTIN_IMAGE) ||
        !(scope->capabilities & REFRAIN_MOD_SCOPE_CAPABILITY_EFFECTS) ||
        !scope->host_core || !scope->host_core_self ||
        scope->host_core->struct_size < REFRAIN_HOST_CORE_VTABLE_SIZE ||
        scope->host_core->abi_major != REFRAIN_HOST_CORE_ABI_MAJOR ||
        !scope->host_core->register_effect ||
        !scope->host_core->register_provider) {
        return REFRAIN_HOST_CORE_HOST_ERROR_VERSION_MISMATCH;
    }
    try {
        auto provider{std::make_unique<provider_impl>(
            std::as_bytes(abi::to_span(scope->builtin_image)))};
        // Register ownership first: rollback and shutdown remove the slot
        // before destroying the instance, even with several hosts in process.
        refrain_host_core_handle_registration effect{};
        const auto cleanup{
            [](void *self) { delete static_cast<provider_impl *>(self); }};
        if (const auto code{scope->host_core->register_effect(
                scope->host_core_self, cleanup, provider.get(), &effect)};
            code != REFRAIN_STATUS_OK) {
            return code;
        }
        refrain_host_core_provider_ref ref{};
        contracts::init_struct(ref);
        ref.self = provider.release();
        ref.vtable = const_cast<refrain_services_data_packs_vtable *>(
            &data_packs_vtable());
        ref.abi_major = REFRAIN_SERVICES_DATA_PACKS_ABI_MAJOR;
        return scope->host_core->register_provider(
            scope->host_core_self,
            contracts::to_borrowed(REFRAIN_SERVICES_DATA_PACKS_SERVICE_ID), {},
            &ref);
    } catch (const std::bad_alloc &) {
        return REFRAIN_HOST_CORE_HOST_ERROR_OUT_OF_MEMORY;
    } catch (...) {
        // boundary: translate construction failures before leaving the C ABI.
        return REFRAIN_HOST_CORE_HOST_ERROR_INTERNAL;
    }
}

auto make_data_vanilla(const refrain_mod_init *init) noexcept
    -> const refrain_mod_desc * {
    if (!init || init->struct_size < sizeof(*init) ||
        init->abi_major != REFRAIN_MOD_ABI_MAJOR) {
        return nullptr;
    }
    static constexpr refrain_mod_desc desc{sizeof(refrain_mod_desc),
                                           REFRAIN_MOD_ABI_MAJOR,
                                           nullptr,
                                           0,
                                           0,
                                           &apply_data};
    return &desc;
}
#else
auto make_data_vanilla(refrain::mod::host &host) -> refrain::status {
    // The provider is recreated for each host load (tests create several
    // hosts; production loads exactly one). The host copies the vtable/self
    // pair into its own stable storage, so the host's frozen registry never
    // points at the next host's instance.
    static std::unique_ptr<provider_impl> provider{};
    provider = std::make_unique<provider_impl>(host.builtin_image_bytes());
    // `abi_major` arms the host's vtable-header check: the generated table
    // starts with (struct_size, abi_major, abi_minor, abi_patch), so a factory
    // built against an incompatible contract fails at registration.
    const refrain::mod::provider_api api{
        .vtable = &data_packs_vtable(),
        .self = provider.get(),
        .abi_major = REFRAIN_SERVICES_DATA_PACKS_ABI_MAJOR};
    auto status{host.register_provider("refrain:data.packs", api, "1.0.0")};
    if (!status) {
        provider.reset();
        return status;
    }
    return refrain::status_ok();
}
#endif

} // namespace

REFR_MOD_STATIC("refrain.data.vanilla", "1.0.0", 1, make_data_vanilla);
