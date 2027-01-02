// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// Exercise the real loader. An unresolved weak function has a null address;
// exporting the host implementation would bind it before the entry runs.
#if defined(REFR_MOD_DYNAMIC_BUILD)
#include <refrain/mod/static_mod.hpp>

#if defined(__ELF__)
namespace refrain::host {
__attribute__((weak, visibility("default"))) auto core_vtable() noexcept
    -> const refrain_host_core_vtable &;
}
#endif

namespace {
auto apply(const refrain_mod_scope *scope, refrain_str) -> refrain_status {
#if defined(__ELF__)
    if (&refrain::host::core_vtable != nullptr) {
        return REFRAIN_HOST_CORE_HOST_ERROR_PERMISSION_DENIED;
    }
#endif
    if (!scope || scope->struct_size < sizeof(*scope) ||
        !(scope->capabilities & REFRAIN_MOD_SCOPE_CAPABILITY_BUILTIN_IMAGE) ||
        !scope->builtin_image.data || !scope->builtin_image.len) {
        return REFRAIN_HOST_CORE_HOST_ERROR_INVALID_ARGUMENT;
    }
    refrain_host_core_handle_registration handle{};
    return scope->host_core->register_effect(
        scope->host_core_self, [](void *) {}, nullptr, &handle);
}

auto make_test_dynamic_mod(const refrain_mod_init *init)
    -> const refrain_mod_desc * {
    if (!init || init->abi_major != REFRAIN_MOD_ABI_MAJOR || !init->host_core ||
        !init->host_core_self) {
        return nullptr;
    }
    static constexpr refrain_mod_desc desc{
        sizeof(refrain_mod_desc), REFRAIN_MOD_ABI_MAJOR, nullptr, 0, 0, &apply};
    return &desc;
}
} // namespace

REFR_MOD_STATIC("refrain.test.dynamic", "1.0.0", 1, make_test_dynamic_mod);
#endif
