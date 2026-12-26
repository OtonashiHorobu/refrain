// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// Minimal external native mod used by the host loader test. Its default
// submod registers a fake provider for `refrain:data.packs` and one reversible
// cleanup effect through the versioned scope API; the host only validates the
// vtable ABI header during registration, so the slots after it are not
// exercised.

#include <refrain/mod/entry.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

struct fake_vtable {
    std::uint32_t struct_size{16};
    std::uint32_t abi_major{1};
    std::uint32_t abi_minor{0};
    std::uint32_t abi_patch{0};
};

fake_vtable g_vtable{};
int g_self{0};

std::atomic<std::uint32_t> g_apply_count{0};
std::atomic<std::uint32_t> g_dispose_count{0};

const char g_first_label[] = "first";
const char g_second_label[] = "second";
const char g_consumer_label[] = "consumer";

void trace(std::string_view line) {
    const char *path{std::getenv("REFRAIN_TEST_EXTERNAL_MOD_TRACE_FILE")};
    if (path == nullptr || path[0] == '\0') {
        return;
    }
    auto *file{std::fopen(path, "ab")};
    if (file == nullptr) {
        return;
    }
    (void)std::fwrite(line.data(), 1, line.size(), file);
    (void)std::fputc('\n', file);
    (void)std::fclose(file);
}

auto env_enabled(const char *name) -> bool {
    const char *value{std::getenv(name)};
    return value != nullptr && value[0] == '1';
}

auto to_str(const char *text) -> refrain_str {
    std::size_t length{0};
    while (text[length] != '\0') {
        ++length;
    }
    return refrain_str{reinterpret_cast<const std::uint8_t *>(text),
                       static_cast<std::uint64_t>(length)};
}

void effect_cleanup(void *context) {
    g_dispose_count.fetch_add(1, std::memory_order_relaxed);
    const auto *label{static_cast<const char *>(context)};
    if (label != nullptr) {
        std::string line{"dispose:"};
        line += label;
        trace(line);
    }
    // The lifecycle tests flip these to prove a failing effect disposer
    // quarantines the instance instead of being called again.
    if (env_enabled("REFRAIN_TEST_EXTERNAL_MOD_FAIL_DISPOSE")) {
        throw std::runtime_error{"effect disposal failure"};
    }
    if (env_enabled("REFRAIN_TEST_EXTERNAL_MOD_THROW_DISPOSE")) {
        throw std::runtime_error{"shutdown cleanup failure"};
    }
}

auto apply(const refrain_mod_scope *scope, refrain_str config)
    -> refrain_status {
    static_cast<void>(config);
    if (scope == nullptr || scope->host_core == nullptr ||
        scope->host_core_self == nullptr ||
        scope->abi_major != REFRAIN_MOD_SCOPE_ABI_MAJOR) {
        return 1;
    }
    g_apply_count.fetch_add(1, std::memory_order_relaxed);
    trace("apply");
    refrain_host_core_provider_ref ref{};
    ref.struct_size =
        static_cast<std::uint32_t>(sizeof(refrain_host_core_provider_ref));
    ref.vtable = &g_vtable;
    ref.self = &g_self;
    ref.abi_major = 1;
    const auto service{to_str("refrain:data.packs")};
    const refrain_str instance{};
    const auto status{scope->host_core->register_provider(
        scope->host_core_self, service, instance, &ref)};
    if (status != REFRAIN_STATUS_OK) {
        return status;
    }
    refrain_host_core_handle_registration first{};
    auto status_effect{scope->host_core->register_effect(
        scope->host_core_self, &effect_cleanup,
        const_cast<char *>(g_first_label), &first)};
    if (status_effect != REFRAIN_STATUS_OK) {
        return status_effect;
    }
    if (env_enabled("REFRAIN_TEST_EXTERNAL_MOD_RELEASE_FIRST")) {
        status_effect =
            scope->host_core->release_effect(scope->host_core_self, first);
        if (status_effect != REFRAIN_STATUS_OK) {
            trace("release:failed");
            if (env_enabled(
                    "REFRAIN_TEST_EXTERNAL_MOD_IGNORE_RELEASE_FAILURE")) {
                return REFRAIN_STATUS_OK;
            }
            return status_effect;
        }
    }
    refrain_host_core_handle_registration second{};
    status_effect = scope->host_core->register_effect(
        scope->host_core_self, &effect_cleanup,
        const_cast<char *>(g_second_label), &second);
    if (status_effect != REFRAIN_STATUS_OK) {
        return status_effect;
    }
    if (env_enabled("REFRAIN_TEST_EXTERNAL_MOD_FAIL_APPLY")) {
        return 5;
    }
    return REFRAIN_STATUS_OK;
}

auto apply_consumer(const refrain_mod_scope *scope, refrain_str config)
    -> refrain_status {
    if (scope == nullptr || scope->host_core == nullptr ||
        scope->host_core_self == nullptr ||
        scope->abi_major != REFRAIN_MOD_SCOPE_ABI_MAJOR) {
        return 1;
    }
    g_apply_count.fetch_add(1, std::memory_order_relaxed);
    std::string line{"apply:consumer"};
    if (config.data != nullptr && config.len > 0) {
        line += " config=";
        line += std::string_view{reinterpret_cast<const char *>(config.data),
                                 static_cast<std::size_t>(config.len)};
    }
    trace(line);
    refrain_host_core_handle_registration effect{};
    auto status{scope->host_core->register_effect(
        scope->host_core_self, &effect_cleanup,
        const_cast<char *>(g_consumer_label), &effect)};
    if (status != REFRAIN_STATUS_OK) {
        return status;
    }
    if (env_enabled("REFRAIN_TEST_EXTERNAL_MOD_FAIL_APPLY")) {
        return 5;
    }
    return REFRAIN_STATUS_OK;
}

auto apply_base(const refrain_mod_scope *scope, refrain_str config)
    -> refrain_status {
    static_cast<void>(config);
    if (scope == nullptr || scope->host_core == nullptr ||
        scope->host_core_self == nullptr ||
        scope->abi_major != REFRAIN_MOD_SCOPE_ABI_MAJOR) {
        return 1;
    }
    trace("apply:base");
    refrain_host_core_provider_ref ref{};
    ref.struct_size =
        static_cast<std::uint32_t>(sizeof(refrain_host_core_provider_ref));
    ref.vtable = &g_vtable;
    ref.self = &g_self;
    ref.abi_major = 1;
    const auto service{to_str("refrain:leaf")};
    const refrain_str instance{};
    const auto status{scope->host_core->register_provider(
        scope->host_core_self, service, instance, &ref)};
    if (status != REFRAIN_STATUS_OK) {
        return status;
    }
    refrain_host_core_handle_registration effect{};
    return scope->host_core->register_effect(
        scope->host_core_self, &effect_cleanup, const_cast<char *>("base"),
        &effect);
}

const refrain_mod_desc g_desc{
    .struct_size = static_cast<std::uint32_t>(sizeof(refrain_mod_desc)),
    .abi_major = REFRAIN_MOD_ABI_MAJOR,
    .submods = nullptr,
    .submod_count = 0,
    .reserved = 0,
    .apply = &apply,
};

// Legacy entry ABI 1 callback descriptor layout used to prove the host
// rejects callback descriptors with a version error.
struct legacy_mod_desc_v1 {
    std::uint32_t struct_size;
    std::uint32_t abi_major;
    void *load_callback;
    void *unload_callback;
    void *unload_ex_callback;
};

const legacy_mod_desc_v1 g_legacy_desc{
    static_cast<std::uint32_t>(sizeof(legacy_mod_desc_v1)),
    1U,
    nullptr,
    nullptr,
    nullptr,
};

const refrain_mod_desc g_missing_apply_desc{
    .struct_size = static_cast<std::uint32_t>(sizeof(refrain_mod_desc)),
    .abi_major = REFRAIN_MOD_ABI_MAJOR,
    .submods = nullptr,
    .submod_count = 0,
    .reserved = 0,
    .apply = nullptr,
};

const refrain_mod_service_requirement g_consumer_requires[] = {
    {
        .struct_size =
            static_cast<std::uint32_t>(sizeof(refrain_mod_service_requirement)),
        .mode = REFRAIN_COMPOSITION_EXCLUSIVE,
        .optional = 0,
        .reserved = 0,
        .service = to_str("refrain:data.packs"),
        .version_range = to_str(">=1.0.0"),
        .instance = {nullptr, 0},
    },
};

const refrain_str g_provider_provides[] = {
    to_str("refrain:data.packs"),
};

const refrain_mod_submod_desc g_submods[] = {
    {
        .struct_size =
            static_cast<std::uint32_t>(sizeof(refrain_mod_submod_desc)),
        .reserved = 0,
        .id = to_str("provider"),
        .requirements = nullptr,
        .requirement_count = 0,
        .reserved2 = 0,
        .provides = g_provider_provides,
        .provides_count = 1,
        .reserved3 = 0,
        .config_schema = {nullptr, 0},
        .apply = &apply,
    },
    {
        .struct_size =
            static_cast<std::uint32_t>(sizeof(refrain_mod_submod_desc)),
        .reserved = 0,
        .id = to_str("consumer"),
        .requirements = g_consumer_requires,
        .requirement_count = 1,
        .reserved2 = 0,
        .provides = nullptr,
        .provides_count = 0,
        .reserved3 = 0,
        .config_schema = to_str("refrain::core::block_pos"),
        .apply = &apply_consumer,
    },
};

const refrain_mod_desc g_submods_desc{
    .struct_size = static_cast<std::uint32_t>(sizeof(refrain_mod_desc)),
    .abi_major = REFRAIN_MOD_ABI_MAJOR,
    .submods = g_submods,
    .submod_count = 2,
    .reserved = 0,
    .apply = nullptr,
};

const refrain_mod_submod_desc g_duplicate_submods[] = {
    g_submods[0],
    g_submods[0],
};

const refrain_mod_desc g_duplicate_submods_desc{
    .struct_size = static_cast<std::uint32_t>(sizeof(refrain_mod_desc)),
    .abi_major = REFRAIN_MOD_ABI_MAJOR,
    .submods = g_duplicate_submods,
    .submod_count = 2,
    .reserved = 0,
    .apply = nullptr,
};
const refrain_mod_service_requirement g_provider_requires_leaf[] = {
    {
        .struct_size =
            static_cast<std::uint32_t>(sizeof(refrain_mod_service_requirement)),
        .mode = REFRAIN_COMPOSITION_EXCLUSIVE,
        .optional = 0,
        .reserved = 0,
        .service = to_str("refrain:leaf"),
        .version_range = to_str(">=1.0.0"),
        .instance = {nullptr, 0},
    },
};

const refrain_str g_leaf_provides[] = {
    to_str("refrain:leaf"),
};

const refrain_mod_submod_desc g_provider_rebuild_submods[] = {
    {
        .struct_size =
            static_cast<std::uint32_t>(sizeof(refrain_mod_submod_desc)),
        .reserved = 0,
        .id = to_str("base"),
        .requirements = nullptr,
        .requirement_count = 0,
        .reserved2 = 0,
        .provides = g_leaf_provides,
        .provides_count = 1,
        .reserved3 = 0,
        .config_schema = {nullptr, 0},
        .apply = &apply_base,
    },
    {
        .struct_size =
            static_cast<std::uint32_t>(sizeof(refrain_mod_submod_desc)),
        .reserved = 0,
        .id = to_str("provider"),
        .requirements = g_provider_requires_leaf,
        .requirement_count = 1,
        .reserved2 = 0,
        .provides = g_provider_provides,
        .provides_count = 1,
        .reserved3 = 0,
        .config_schema = {nullptr, 0},
        .apply = &apply,
    },
    {
        .struct_size =
            static_cast<std::uint32_t>(sizeof(refrain_mod_submod_desc)),
        .reserved = 0,
        .id = to_str("consumer"),
        .requirements = g_consumer_requires,
        .requirement_count = 1,
        .reserved2 = 0,
        .provides = nullptr,
        .provides_count = 0,
        .reserved3 = 0,
        .config_schema = to_str("refrain::core::block_pos"),
        .apply = &apply_consumer,
    },
};

const refrain_mod_desc g_provider_rebuild_desc{
    .struct_size = static_cast<std::uint32_t>(sizeof(refrain_mod_desc)),
    .abi_major = REFRAIN_MOD_ABI_MAJOR,
    .submods = g_provider_rebuild_submods,
    .submod_count = 3,
    .reserved = 0,
    .apply = nullptr,
};
const refrain_mod_submod_desc g_bad_requirement_count_submods[] = {
    {
        .struct_size =
            static_cast<std::uint32_t>(sizeof(refrain_mod_submod_desc)),
        .reserved = 0,
        .id = to_str("refrain.test.life.native"),
        .requirements = nullptr,
        .requirement_count = 0xFFFFFFFFu,
        .reserved2 = 0,
        .provides = nullptr,
        .provides_count = 0,
        .reserved3 = 0,
        .config_schema = {nullptr, 0},
        .apply = &apply,
    },
};

const refrain_mod_desc g_bad_requirement_count_desc{
    .struct_size = static_cast<std::uint32_t>(sizeof(refrain_mod_desc)),
    .abi_major = REFRAIN_MOD_ABI_MAJOR,
    .submods = g_bad_requirement_count_submods,
    .submod_count = 1,
    .reserved = 0,
    .apply = nullptr,
};

const refrain_str g_null_provides[] = {
    {nullptr, 8},
};

const refrain_mod_submod_desc g_null_provides_submods[] = {
    {
        .struct_size =
            static_cast<std::uint32_t>(sizeof(refrain_mod_submod_desc)),
        .reserved = 0,
        .id = to_str("refrain.test.life.native"),
        .requirements = nullptr,
        .requirement_count = 0,
        .reserved2 = 0,
        .provides = g_null_provides,
        .provides_count = 1,
        .reserved3 = 0,
        .config_schema = {nullptr, 0},
        .apply = &apply,
    },
};

const refrain_mod_desc g_null_provides_desc{
    .struct_size = static_cast<std::uint32_t>(sizeof(refrain_mod_desc)),
    .abi_major = REFRAIN_MOD_ABI_MAJOR,
    .submods = g_null_provides_submods,
    .submod_count = 1,
    .reserved = 0,
    .apply = nullptr,
};

} // namespace

/// Observation points for the host lifecycle test: the loaded module and the
/// test binary are separate link units, so the counters cross the boundary
/// through exported functions.
extern "C" {
REFRAIN_EXPORT auto refrain_test_external_apply_count() -> std::uint32_t {
    return g_apply_count.load(std::memory_order_relaxed);
}
REFRAIN_EXPORT auto refrain_test_external_dispose_count() -> std::uint32_t {
    return g_dispose_count.load(std::memory_order_relaxed);
}
REFRAIN_EXPORT auto refrain_mod_main_legacy(const refrain_mod_init *init)
    -> const refrain_mod_desc * {
    static_cast<void>(init);
    return reinterpret_cast<const refrain_mod_desc *>(&g_legacy_desc);
}
REFRAIN_EXPORT auto refrain_mod_main_missing_apply(const refrain_mod_init *init)
    -> const refrain_mod_desc * {
    static_cast<void>(init);
    return &g_missing_apply_desc;
}
REFRAIN_EXPORT auto refrain_mod_main_submods(const refrain_mod_init *init)
    -> const refrain_mod_desc * {
    static_cast<void>(init);
    return &g_submods_desc;
}
REFRAIN_EXPORT auto
refrain_mod_main_duplicate_submods(const refrain_mod_init *init)
    -> const refrain_mod_desc * {
    static_cast<void>(init);
    return &g_duplicate_submods_desc;
}
REFRAIN_EXPORT auto
refrain_mod_main_provider_rebuild(const refrain_mod_init *init)
    -> const refrain_mod_desc * {
    static_cast<void>(init);
    return &g_provider_rebuild_desc;
}
REFRAIN_EXPORT auto
refrain_mod_main_bad_requirement_count(const refrain_mod_init *init)
    -> const refrain_mod_desc * {
    static_cast<void>(init);
    return &g_bad_requirement_count_desc;
}
REFRAIN_EXPORT auto refrain_mod_main_null_provides(const refrain_mod_init *init)
    -> const refrain_mod_desc * {
    static_cast<void>(init);
    return &g_null_provides_desc;
}
}

REFRAIN_MOD_MAIN(refrain_mod_main) {
    static_cast<void>(init);
    return &g_desc;
}
