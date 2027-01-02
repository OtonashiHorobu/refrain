# SPDX-License-Identifier: MIT
#
# SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

cmake_minimum_required(VERSION 4.2)
project(Refrain VERSION 0.1.0 LANGUAGES C CXX)

include(cmake/refrain_options.cmake)

# Build-time mod profiles: resolve the selected profile into the one list that
# drives the compiled mod sources, the built-in image and the default gamepack.
include(cmake/refrain_mod_profile.cmake)
refrain_resolve_mod_profile()

if(REFRAIN_COVERAGE)
    # Coverage and LTO are mutually exclusive: LTO discards the counters. The
    # sanitizers replace the allocator and abort on the first report, so a
    # coverage build that also instruments for a race would not finish a suite.
    if(REFRAIN_LTO OR REFRAIN_SANITIZE)
        message(FATAL_ERROR
                "REFRAIN_COVERAGE=ON needs REFRAIN_LTO=OFF and no REFRAIN_SANITIZE")
    endif()
    # The project strips the source root from __FILE__ for reproducible builds,
    # and gcov then records a path relative to the object directory, where the
    # source does not exist. Map the root onto itself so gcov sees real paths.
    add_compile_options(--coverage -O0 -g
                        "-ffile-prefix-map=${PROJECT_SOURCE_DIR}/=${PROJECT_SOURCE_DIR}/")
    add_link_options(--coverage)
endif()

if(REFRAIN_DEBUG_ASSERTS)
    # An unoptimised build is a correctness gate, not a slow release build: the
    # standard library removes its precondition checks as soon as optimisation
    # is on, so this configuration is the only place a violated precondition
    # (reading the error of a successful result, an out-of-range subscript) is
    # diagnosed instead of silently producing a value. `_GLIBCXX_ASSERTIONS`
    # states the requirement rather than letting the toolchain infer it from the
    # absence of optimisation, and `-UNDEBUG` keeps the project's own assertions
    # and the fortify headers active in the same run.
    if(REFRAIN_LTO OR REFRAIN_SANITIZE OR REFRAIN_COVERAGE)
        message(FATAL_ERROR
                "REFRAIN_DEBUG_ASSERTS=ON needs REFRAIN_LTO=OFF, "
                "REFRAIN_COVERAGE=OFF and no REFRAIN_SANITIZE")
    endif()
    add_compile_options(-O0 -g -UNDEBUG -D_GLIBCXX_ASSERTIONS)
endif()

# LTO support probe: check_ipo_supported links a small program with the
# toolchain (no run), so it also works for the MinGW cross build. The
# sanitizer builds and MSVC opt out through REFRAIN_LTO/refrain_apply_lto.
if(REFRAIN_LTO AND NOT REFRAIN_SANITIZE AND NOT MSVC)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT REFRAIN_IPO_SUPPORTED LANGUAGES C CXX)
    if(NOT REFRAIN_IPO_SUPPORTED)
        message(STATUS "[Refrain] LTO requested but unsupported; disabling it")
    endif()
else()
    set(REFRAIN_IPO_SUPPORTED OFF)
endif()

set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(MSVC)
    # CMake 4.4's MSVC module stops at C++23; MSVC maps 23 to /std:c++latest,
    # which enables the C++26 preview features the toolset implements.
    set(CMAKE_CXX_STANDARD 23)
endif()
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(BUILD_SHARED_LIBS OFF)
# The engine does not use C++26 modules. CMake 4.x defaults
# CMAKE_CXX_SCAN_FOR_MODULES to ON for C++26, which injects
# -fmodules-ts/-fmodule-mapper/-fdeps-format into every translation unit
# (slower builds, unparsable by clangd/clang tools). Turn it off.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
# windows.h defines min/max macros that collide with std::min/std::max and
# std::numeric_limits<T>::max(). The engine never wants those macros.
if(WIN32)
    add_compile_definitions(NOMINMAX)
endif()
if(MSVC)
    # getenv/sprintf-style APIs are used deliberately; the secure-CRT
    # deprecation warnings do not describe a defect here.
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
endif()

# Microarchitecture level for code generation, mapped per target architecture.
include(cmake/refrain_arch.cmake)
refrain_apply_arch_level("${REFRAIN_ARCH_LEVEL}")

# The Windows x64 ABI guarantees 16-byte stack alignment only. AVX2 code
# generation may keep 32-byte vector values in a frame and spill them with an
# aligned 256-bit store; in a large frame the store can run with the stack
# aligned to 16 bytes and raise 0xC0000005. Prefer 128-bit vectors for the
# MinGW x86-64-v3 build: AVX2 stays enabled for everything else, and only the
# 32-byte vector code generation that requires 32-byte stack alignment is
# dropped.
if(MINGW AND REFRAIN_ARCH_LEVEL STREQUAL "x86-64-v3")
    add_compile_options(-mprefer-vector-width=128)
endif()

# Sanitizer instrumentation for every first-party target (the CI matrix uses
# dedicated ASan/UBSan and TSan builds; Release timings stay unaffected).
if(REFRAIN_SANITIZE)
    if(MSVC)
        message(FATAL_ERROR "REFRAIN_SANITIZE requires GCC or Clang")
    endif()
    message(STATUS "[Refrain] sanitizers: ${REFRAIN_SANITIZE}")
    # GCC 16's -Wmaybe-uninitialized reports false positives at -O3 once the
    # sanitizer instrumentation is inlined; keep the warning out of the gate.
    add_compile_options(-fsanitize=${REFRAIN_SANITIZE} -fno-omit-frame-pointer
                        -g -Wno-maybe-uninitialized)
    add_link_options(-fsanitize=${REFRAIN_SANITIZE})
    # Test code uses this to skip the deliberate-fault child-process test: the
    # ASan/UBSan/TSan runtimes intercept intentionally undefined behaviour
    # (the null dereference is expected to be flagged by UBSan), so "died by
    # signal" cannot be observed faithfully under instrumentation. The signal
    # contract is covered by the regular build.
    add_compile_definitions(REFRAIN_SANITIZE_BUILD=1)
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE
        "Release"
        CACHE STRING "Build type" FORCE)
endif()

# A plain `cmake -S . -B build` without the Conan toolchain must still
# produce a sensible version string instead of "Refrain ".
if(NOT REFRAIN_VERSION)
    set(REFRAIN_VERSION "${PROJECT_VERSION}")
endif()
set(REFRAIN_VERSION "${REFRAIN_VERSION}" CACHE STRING "Refrain release version")
# `project(VERSION)` accepts numeric components only, while the Conan package
# version carries a pre-release suffix. Both must name the same release, so a
# version whose numeric components differ from the project version is a
# configuration error instead of a binary and an exported package that claim
# different API versions.
if(NOT REFRAIN_VERSION MATCHES "^${PROJECT_VERSION}([-+][0-9A-Za-z.+-]*)?$")
    message(FATAL_ERROR
            "REFRAIN_VERSION '${REFRAIN_VERSION}' does not carry the CMake "
            "project version '${PROJECT_VERSION}' as its numeric components; "
            "update conanfile.py and CMakeLists.txt together")
endif()
set(REFRAIN_BRANCH "${REFRAIN_BRANCH}" CACHE STRING "Git branch name")
set(REFRAIN_COMMIT "${REFRAIN_COMMIT}" CACHE STRING "Git commit hash")
set(REFRAIN_OUTPUT_DIR "${CMAKE_BINARY_DIR}/bin" CACHE STRING "Runtime output dir")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${REFRAIN_OUTPUT_DIR}")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

# Java never contracts a multiply and an add into one FMA, and world
# generation must reproduce Java's float/double results bit for bit. Keep
# contraction off for every first-party target; -ffast-math is forbidden.
if(NOT MSVC)
    add_compile_options(-ffp-contract=off)
endif()

include(cmake/refrain_target.cmake)

# The parser and validator have no third-party dependencies. Instrument their
# translation units directly so coverage includes the grammar and semantics,
# not just the harness.
option(REFRAIN_SCHEMA_FUZZ_ONLY "Configure only the schema libFuzzer target" OFF)
if(REFRAIN_BUILD_FUZZ OR REFRAIN_SCHEMA_FUZZ_ONLY)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "libFuzzer targets require Clang")
    endif()
    add_executable(refrain-fuzz-schema
                   test/schema/fuzz_schema.cpp
                   test/schema/schema_oracle.cpp
                   tools/schema/diagnostic.cpp
                   tools/schema/lexer.cpp
                   tools/schema/parser.cpp
                   tools/schema/sema.cpp
                   src/core/error.cpp)
    target_include_directories(refrain-fuzz-schema PRIVATE tools test/schema
                               "${PROJECT_SOURCE_DIR}/include")
    target_compile_options(refrain-fuzz-schema PRIVATE -fsanitize=fuzzer,address,undefined
                           -fno-sanitize-recover=all -fno-omit-frame-pointer)
    target_link_options(refrain-fuzz-schema PRIVATE -fsanitize=fuzzer,address,undefined)
    refrain_apply_warnings(refrain-fuzz-schema)
    set_target_properties(refrain-fuzz-schema PROPERTIES
                          INTERPROCEDURAL_OPTIMIZATION FALSE)
    if(REFRAIN_SCHEMA_FUZZ_ONLY)
        return()
    endif()
endif()

# --- third-party (Conan / CMakeDeps) --------------------------------------
find_package(spdlog CONFIG REQUIRED)
find_package(fmt CONFIG REQUIRED)
find_package(CLI11 CONFIG REQUIRED)
find_package(glaze CONFIG REQUIRED)
find_package(xxHash CONFIG REQUIRED)
find_package(simdjson CONFIG REQUIRED)
# Highway is the portable SIMD layer for world generation kernels: one source
# for SSE/AVX2/AVX-512 and NEON/SVE, with the scalar fallback on every target.
find_package(highway CONFIG REQUIRED)
find_package(libzip CONFIG REQUIRED)
# Content block compression (zstd) and content hashing (BLAKE3), ML-DSA-65
# signatures for signed `.rfmod` manifests (OpenSSL EVP) and zlib for NBT
# gzip/zlib payloads (zlib-ng drop-in).
find_package(zstd CONFIG REQUIRED)
find_package(lz4 CONFIG REQUIRED)
find_package(blake3 CONFIG REQUIRED)
find_package(ZLIB CONFIG REQUIRED)
# libarchive reads `.rfmod` tar (ustar/PAX/GNU) from memory, crc32c replaces
# the hand-written container checksum table. Both are implementation details
# consumed PRIVATE below; public headers never include <archive.h> or
# <crc32c/crc32c.h>.
find_package(LibArchive CONFIG REQUIRED)
find_package(Crc32c CONFIG REQUIRED)
# Standalone Asio is the async/network runtime base. The CCI recipe is a
# header-only interface target (`asio::asio`) that also exports
# ASIO_STANDALONE, so no Boost headers are needed. Asio is private to the
# kernel and network implementations; no public header includes it. Every
# translation unit that includes Asio must use the same feature macros so
# inline executor and allocator definitions are identical across the process.
find_package(Threads REQUIRED)
set(OpenSSL_DIR "${CMAKE_BINARY_DIR}/generators" CACHE PATH "" FORCE)
find_package(OpenSSL CONFIG REQUIRED)
find_package(CURL REQUIRED)
find_package(asio CONFIG REQUIRED)
# EnTT backs the simulation entity storage; the reflection facade also uses it
# as a metadata backend. The simulation always needs it, so the package is
# found unconditionally even when the reflection glue is disabled.
find_package(EnTT CONFIG REQUIRED)
if(REFRAIN_BUILD_TESTS)
    find_package(ut CONFIG REQUIRED)
endif()
if(REFRAIN_BUILD_BENCH)
    find_package(benchmark CONFIG REQUIRED)
endif()

if(REFRAIN_WITH_CRASHPAD)
    find_package(crashpad CONFIG REQUIRED)
endif()

if(REFRAIN_WITH_WASM)
    find_package(wasmtime CONFIG REQUIRED)
endif()

if(REFRAIN_USE_REFLECTION)
    find_package(refl-cpp CONFIG REQUIRED)
    find_package(magic_enum CONFIG REQUIRED)

    # Reflection backend facade (include/refrain/reflect.hpp). Business code
    # only includes the facade; the backend libraries are consumed as imported
    # targets, i.e. their includes are treated as SYSTEM (-isystem), which
    # keeps refl-cpp 0.12.4's C++17-era trait usage from breaking the project's
    # -Werror build under C++26.
    add_library(refrain-reflect INTERFACE)
    target_link_libraries(refrain-reflect INTERFACE refl-cpp::refl-cpp
                                                   magic_enum::magic_enum)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        # Clang may still warn through -isystem for some refl-cpp
        # deprecations; scope the suppression to reflection consumers.
        target_compile_options(refrain-reflect INTERFACE
                               -Wno-deprecated-declarations)
    endif()
endif()

if(REFRAIN_WITH_MIMALLOC)
    find_package(mimalloc CONFIG REQUIRED)
endif()

# --- generated version ----------------------------------------------------
# The version module also carries the build-time mod profile: the profile name,
# a build id over the resolved mod list and the mod ids themselves. Tools and
# the server read this table to reject a gamepack/mods.lock that pins a mod the
# binary does not contain.
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/generated")

list(LENGTH REFRAIN_RESOLVED_MODS reform_mod_count)
if(reform_mod_count GREATER 0)
    string(APPEND REFRAIN_MOD_ARRAYS
           "constexpr std::array<std::string_view, ${reform_mod_count}> k_mods{\n")
    foreach(reform_id IN LISTS REFRAIN_RESOLVED_MODS)
        string(APPEND REFRAIN_MOD_ARRAYS "    \"${reform_id}\",\n")
    endforeach()
    string(APPEND REFRAIN_MOD_ARRAYS "};\n")
else()
    string(APPEND REFRAIN_MOD_ARRAYS
           "constexpr std::array<std::string_view, 0> k_mods{};\n")
endif()
list(LENGTH REFRAIN_RESOLVED_DYNAMIC reform_dynamic_count)
if(reform_dynamic_count GREATER 0)
    string(APPEND REFRAIN_MOD_ARRAYS
           "constexpr std::array<dynamic_module_record, ${reform_dynamic_count}> k_dynamic_modules{\n")
    foreach(reform_id IN LISTS REFRAIN_RESOLVED_DYNAMIC)
        string(APPEND REFRAIN_MOD_ARRAYS
               "    dynamic_module_record{.id = \"${reform_id}\",\n"
               "                          .filename = \"refrain-mod-${reform_id}.so\"},\n")
    endforeach()
    string(APPEND REFRAIN_MOD_ARRAYS "};\n")
else()
    string(APPEND REFRAIN_MOD_ARRAYS
           "constexpr std::array<dynamic_module_record, 0> k_dynamic_modules{};\n")
endif()
configure_file(cmake/version.cpp.in "${CMAKE_BINARY_DIR}/generated/version.cpp"
               @ONLY)

# The resolved profile (same schema as profiles/<name>.toml) is written next to
# the build: release packaging and CI read it instead of re-parsing CMake
# state. `build_id` is the identity recorded in mods.lock and build info.
set(REFRAIN_RESOLVED_PROFILE_TOML
    "${CMAKE_BINARY_DIR}/generated/mod_profile.toml")
set(reform_mod_list_text "")
foreach(reform_id IN LISTS REFRAIN_RESOLVED_MODS)
    string(APPEND reform_mod_list_text "    \"${reform_id}\",\n")
endforeach()
set(reform_dynamic_list_text "")
foreach(reform_id IN LISTS REFRAIN_RESOLVED_DYNAMIC)
    string(APPEND reform_dynamic_list_text "    \"${reform_id}\",\n")
endforeach()
set(REFRAIN_RESOLVED_PROFILE_TEXT
    "# Generated by CMake from profiles/${REFRAIN_MOD_PROFILE_NAME}.toml; do not edit.\n")
string(APPEND REFRAIN_RESOLVED_PROFILE_TEXT
       "name = \"${REFRAIN_MOD_PROFILE_NAME}\"\n")
string(APPEND REFRAIN_RESOLVED_PROFILE_TEXT
       "description = \"${REFRAIN_MOD_PROFILE_DESCRIPTION}\"\n")
string(APPEND REFRAIN_RESOLVED_PROFILE_TEXT
       "gamepack = \"${REFRAIN_MOD_GAMEPACK_RESOLVED}\"\n")
string(APPEND REFRAIN_RESOLVED_PROFILE_TEXT
       "link = \"${REFRAIN_MOD_LINK_MODE}\"\n")
string(APPEND REFRAIN_RESOLVED_PROFILE_TEXT
       "build_id = \"${REFRAIN_MOD_BUILD_ID}\"\n")
string(APPEND REFRAIN_RESOLVED_PROFILE_TEXT
       "mods = [\n${reform_mod_list_text}]\n")
string(APPEND REFRAIN_RESOLVED_PROFILE_TEXT
       "dynamic = [\n${reform_dynamic_list_text}]\n")
if(EXISTS "${REFRAIN_RESOLVED_PROFILE_TOML}")
    file(READ "${REFRAIN_RESOLVED_PROFILE_TOML}" reform_previous_profile)
else()
    set(reform_previous_profile "")
endif()
if(NOT reform_previous_profile STREQUAL REFRAIN_RESOLVED_PROFILE_TEXT)
    file(WRITE "${REFRAIN_RESOLVED_PROFILE_TOML}"
         "${REFRAIN_RESOLVED_PROFILE_TEXT}")
endif()

# --- platform (the ONLY layer allowed to call OS APIs) ---------------------
if(WIN32)
    set(REFRAIN_PLATFORM_IMPL_DIR windows)
else()
    set(REFRAIN_PLATFORM_IMPL_DIR posix)
endif()

refrain_add_library(
    refrain-platform
    src/platform/${REFRAIN_PLATFORM_IMPL_DIR}/dynamic_library.cpp
    src/platform/${REFRAIN_PLATFORM_IMPL_DIR}/file.cpp
    src/platform/${REFRAIN_PLATFORM_IMPL_DIR}/mmap.cpp
    src/platform/${REFRAIN_PLATFORM_IMPL_DIR}/process.cpp
    src/platform/${REFRAIN_PLATFORM_IMPL_DIR}/random_access_file.cpp
    src/platform/${REFRAIN_PLATFORM_IMPL_DIR}/subprocess.cpp
    src/platform/${REFRAIN_PLATFORM_IMPL_DIR}/thread.cpp)
target_include_directories(refrain-platform PUBLIC
                           $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>)
# dlopen lives in libc on glibc >= 2.34, separate libdl on older systems.
# fmt formats the random-access-file diagnostics (same convention as the rest
# of the engine); it is already a kernel dependency.
target_link_libraries(refrain-platform PRIVATE ${CMAKE_DL_LIBS} fmt::fmt)
add_library(Refrain::Platform ALIAS refrain-platform)

# --- kernel ---------------------------------------------------------------
refrain_add_library(
    refrain-kernel
    src/core/error.cpp
    src/core/log.cpp
    src/core/time.cpp
    src/core/memory.cpp
    src/core/global_allocator.cpp
    src/core/jobs.cpp
    src/core/event.cpp
    src/core/schedule.cpp
    src/core/config.cpp
    src/core/io.cpp
    src/core/async.cpp
    src/kernel/service_registry.cpp
    src/montage/scope.cpp
    src/montage/submod.cpp
    src/montage/activation.cpp
    src/montage/task_group.cpp
    src/kernel/crash.cpp
    "${CMAKE_BINARY_DIR}/generated/version.cpp")

target_include_directories(refrain-kernel PUBLIC
                           $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>)
# fmt is part of the kernel's public surface: include/refrain/core/log.hpp
# includes <fmt/format.h>, so every consumer needs its include directory.
# spdlog and glaze stay implementation details of src/core/log.cpp and
# src/core/config.cpp; on a static library CMake still propagates them to the
# link line as $<LINK_ONLY:...>, so consumers link without seeing their headers.
# Platform headers are part of the kernel's public surface
# (`include/refrain/core/jobs.hpp`, `include/refrain/app/host_context.hpp`).
# The platform layer has no kernel dependency, so this link stays one-way.
target_link_libraries(refrain-kernel PUBLIC fmt::fmt refrain-contracts
                                            refrain-platform)
target_link_libraries(refrain-kernel PRIVATE spdlog::spdlog_header_only
                                             glaze::glaze)
target_compile_definitions(
    refrain-kernel
    PUBLIC REFRAIN_WITH_CRASHPAD=$<BOOL:${REFRAIN_WITH_CRASHPAD}>
           REFRAIN_USE_REFLECTION=$<BOOL:${REFRAIN_USE_REFLECTION}>
           REFRAIN_WITH_MIMALLOC=$<BOOL:${REFRAIN_WITH_MIMALLOC}>
           REFRAIN_MIMALLOC_OVERRIDE_NEW=$<BOOL:${REFRAIN_MIMALLOC_OVERRIDE_NEW}>)
if(REFRAIN_WITH_MIMALLOC)
    target_link_libraries(refrain-kernel PRIVATE mimalloc-static)
endif()
if(REFRAIN_WITH_CRASHPAD)
    target_link_libraries(refrain-kernel PRIVATE crashpad::client)
endif()

# Asio is PRIVATE to the kernel; include/refrain/core/async.hpp and
# include/montage/task_group.hpp expose PIMPL handles only. The CCI asio target
# already carries ASIO_STANDALONE; ASIO_NO_DEPRECATED keeps the deprecated
# Asio 1.x interfaces out of the build. ASIO_NO_TYPEID is required because the
# whole project builds with -fno-rtti (Asio's any_io_executor uses typeid to
# detect same-context executors; the portable branch tracks outstanding work
# instead). The network target uses the same two defines and neither target
# defines ASIO_HAS_IO_URING, so all Asio translation units share one inline
# configuration.
target_link_libraries(refrain-kernel PRIVATE asio::asio)
if(WIN32)
    # Standalone Asio's Windows backend calls Winsock (WSAStartup/WSACleanup);
    # the import library is not implicit with MinGW.
    target_link_libraries(refrain-kernel PRIVATE ws2_32)
endif()
target_compile_definitions(refrain-kernel PRIVATE ASIO_NO_DEPRECATED=1
                                                  ASIO_NO_TYPEID=1)

# Reflection is part of the kernel's public surface (PUBLIC linkage): any
# target linking refrain-kernel can include <refrain/reflect.hpp> without extra
# wiring, while backend headers never enter the kernel's own translation units.
if(REFRAIN_USE_REFLECTION)
    target_link_libraries(refrain-kernel PUBLIC refrain-reflect)
endif()

add_library(Refrain::Kernel ALIAS refrain-kernel)

# --- contracts (generated headers arrive with the schema toolchain) -------
add_library(refrain-contracts INTERFACE)
# The installed layout merges include/ and sdk/generated/{c,cpp} into
# ${CMAKE_INSTALL_INCLUDEDIR}, so it needs a single INSTALL_INTERFACE include
# directory; the generated headers are installed too, otherwise the headers
# would be unusable in the install tree.
target_include_directories(refrain-contracts INTERFACE
                           $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
                           $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/sdk/generated/c>
                           $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/sdk/generated/cpp>
                           $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
add_library(Refrain::Contracts ALIAS refrain-contracts)
set_target_properties(refrain-contracts PROPERTIES EXPORT_NAME Contracts)

# --- schema toolchain (hand-written RSC/RIDL parser + deterministic emitters)
refrain_add_library(
    refrain-schema
    tools/schema/diagnostic.cpp
    tools/schema/lexer.cpp
    tools/schema/parser.cpp
    tools/schema/sema.cpp
    tools/schema/emit_ridl.cpp
    tools/schema/emit_rsc.cpp
    tools/schema/generator.cpp)
target_include_directories(refrain-schema PUBLIC
                           $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/tools>
                           $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>)
target_link_libraries(refrain-schema PRIVATE refrain-kernel xxHash::xxhash)
add_library(Refrain::Schema ALIAS refrain-schema)

# --- JSON codec facade ------------------------------------------------------
# Shared lower-layer JSON codec used by archive packaging and data formats.
# Keeping it in its own target lets archive parse and serialize manifests
# without depending on the data layer that itself consumes archive containers.
refrain_add_library(refrain-json src/data/json.cpp)
target_link_libraries(refrain-json PUBLIC refrain-kernel
                                         PRIVATE simdjson::simdjson)
add_library(Refrain::Json ALIAS refrain-json)

# --- archive (zip reader + data manifest) ----------------------------------
refrain_add_library(refrain-archive
    src/archive/zip.cpp
    src/archive/manifest.cpp
    src/archive/game_jar.cpp)
target_link_libraries(refrain-archive PUBLIC refrain-kernel refrain-json
                                          PRIVATE libzip::zip)
add_library(Refrain::Archive ALIAS refrain-archive)

# --- data layer: pack containers, VFS, JSON/NBT codecs, registry, cook ------
# New implementation files are picked up automatically: this target uses
# GLOB_RECURSE with CONFIGURE_DEPENDS (below), so a new `src/data/*.cpp` is
# compiled without editing this file.
file(GLOB_RECURSE REFRAIN_DATA_SOURCES CONFIGURE_DEPENDS
     "${PROJECT_SOURCE_DIR}/src/data/*.cpp")
list(REMOVE_ITEM REFRAIN_DATA_SOURCES "${PROJECT_SOURCE_DIR}/src/data/json.cpp")
refrain_add_library(refrain-data ${REFRAIN_DATA_SOURCES})
target_link_libraries(refrain-data PUBLIC refrain-kernel refrain-json
                                       PRIVATE refrain-archive
                                              zstd::libzstd_static
                                              BLAKE3::blake3 ZLIB::ZLIB
                                              # ML-DSA-65 signatures for
                                              # signed `.rfmod` manifests:
                                              # OpenSSL EVP is consumed PRIVATE;
                                              # public headers never include
                                              # <openssl/...>.
                                              openssl::openssl
                                              # container/index/record checksums
                                              # (replaces the hand-written
                                              # CRC32C table); PRIVATE keeps
                                              # <crc32c/crc32c.h> out of the
                                              # public API.
                                              Crc32c::crc32c)
add_library(Refrain::Data ALIAS refrain-data)

# --- world storage: model, RWF v1 container, Anvil interop ------------------
# New `src/world/*.cpp` files are compiled without editing this file.
file(GLOB_RECURSE REFRAIN_WORLD_SOURCES CONFIGURE_DEPENDS
     "${PROJECT_SOURCE_DIR}/src/world/*.cpp")
refrain_add_library(refrain-world ${REFRAIN_WORLD_SOURCES})
# refrain-contracts carries the generated storage model (schema/storage/chunk.rsc)
# that include/refrain/world/model.hpp exposes; that generated header uses net
# wire primitives, so refrain-net is a public dependency too. Compression
# libraries stay PRIVATE so their headers never leak into the public API.
target_link_libraries(refrain-world PUBLIC refrain-kernel refrain-contracts
                                        refrain-net refrain-worldgen
                                        PRIVATE refrain-data
                                               zstd::libzstd_static
                                               LZ4::lz4_static
                                               xxHash::xxhash
                                               Crc32c::crc32c ZLIB::ZLIB)
add_library(Refrain::World ALIAS refrain-world)

# --- world generation: random sources, registries, pipelines ---------------
# Grows in phases; phase 1 covers the Java-semantics shim, MD5-derived seeds and
# the random sources. New src/worldgen/*.cpp files are picked up without
# editing this file.
file(GLOB_RECURSE REFRAIN_WORLDGEN_SOURCES CONFIGURE_DEPENDS
     "${PROJECT_SOURCE_DIR}/src/worldgen/*.cpp")
refrain_add_library(refrain-worldgen ${REFRAIN_WORLDGEN_SOURCES})
target_link_libraries(refrain-worldgen PUBLIC refrain-kernel refrain-data
                                             refrain-archive highway::highway)
if(REFRAIN_CLIMATE_TIE_STATS)
    # PUBLIC so the benchmark that reports the counters is compiled against the
    # same instrumentation. The macro is off by default and the counters do not
    # exist in any other build.
    target_compile_definitions(refrain-worldgen PUBLIC
                               REFRAIN_CLIMATE_TIE_STATS=1)
endif()
add_library(Refrain::WorldGen ALIAS refrain-worldgen)

# --- command dispatch: flat graph, parsers, immutable snapshots ------------
# Gameplay code registers literals/arguments here; the network adapter converts
# command::tree into its own packet representation. This target intentionally
# has no net/world/server dependency; the data layer supplies shared resource
# identifiers used by argument parsers. New src/command/*.cpp files are picked
# up without editing this file.
file(GLOB_RECURSE REFRAIN_COMMAND_SOURCES CONFIGURE_DEPENDS
     "${PROJECT_SOURCE_DIR}/src/command/*.cpp")
refrain_add_library(refrain-command ${REFRAIN_COMMAND_SOURCES})
target_link_libraries(refrain-command PUBLIC refrain-kernel refrain-data
                                           PRIVATE fmt::fmt)
add_library(Refrain::Command ALIAS refrain-command)

# --- permissions: default resolver policy and consumer helper --------------
# The built-in `refrain.permissions` mod serves the `refrain:permissions` chain
# contract. Its node grammar and configuration-driven policy are an ordinary
# library so the mod, the tests and in-tree consumers share one implementation;
# the ABI adapter itself lives with the mod. This target is not a dependency of
# the core modules: a composition that omits the mod simply has no permission
# service.
file(GLOB REFRAIN_PERMISSIONS_SOURCES CONFIGURE_DEPENDS
     "${PROJECT_SOURCE_DIR}/src/permissions/*.cpp")
refrain_add_library(refrain-permissions ${REFRAIN_PERMISSIONS_SOURCES})
target_link_libraries(refrain-permissions PUBLIC refrain-kernel
                                              refrain-contracts
                                       PRIVATE fmt::fmt)
add_library(Refrain::Permissions ALIAS refrain-permissions)

# --- simulation runtime: block registry, loaded chunks, tickets -------------
# New src/sim files are picked up without editing this file.
file(GLOB_RECURSE REFRAIN_SIM_SOURCES CONFIGURE_DEPENDS
     "${PROJECT_SOURCE_DIR}/src/sim/*.cpp")
refrain_add_library(refrain-sim ${REFRAIN_SIM_SOURCES})
target_link_libraries(refrain-sim PUBLIC refrain-kernel refrain-world
                                       refrain-data refrain-contracts
                                       PRIVATE EnTT::EnTT)
add_library(Refrain::Sim ALIAS refrain-sim)

# --- protocol facade: versioned generated message schemas -------------------
# Header-only facade over the generated protocol version. Generated schemas
# depend on net wire primitives, so the facade links net and net never links
# back into protocol.
add_library(refrain-protocol INTERFACE)
target_link_libraries(refrain-protocol INTERFACE refrain-net refrain-contracts)
add_library(Refrain::Protocol ALIAS refrain-protocol)

# --- network protocol: wire codec, frame, transport, sessions --------------
# New src/net files are picked up without editing this file. OpenSSL is linked
# privately by the online-mode crypto unit; it never appears in a public header.
file(GLOB_RECURSE REFRAIN_NET_SOURCES CONFIGURE_DEPENDS
     "${PROJECT_SOURCE_DIR}/src/net/*.cpp")
refrain_add_library(refrain-net ${REFRAIN_NET_SOURCES})
target_include_directories(refrain-net PUBLIC
                           $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/sdk/generated/cpp>)
target_link_libraries(refrain-net PUBLIC refrain-kernel refrain-data
                                         refrain-contracts
                                        PRIVATE ZLIB::ZLIB asio::asio
                                               Threads::Threads openssl::openssl
                                               CURL::libcurl)
target_compile_definitions(refrain-net PRIVATE ASIO_NO_DEPRECATED=1
                                              ASIO_NO_TYPEID=1
                                              REFRAIN_WITH_OPENSSL=1
                                              REFRAIN_WITH_CURL=1)
if(WIN32)
    # Standalone Asio's Windows backend uses AcceptEx and GetAcceptExSockaddrs
    # from mswsock; MSVC pulls the import library in with a pragma, MinGW needs
    # it explicitly.
    target_link_libraries(refrain-net PRIVATE mswsock)
endif()
add_library(Refrain::Net ALIAS refrain-net)

# --- session: gameplay player table and entity visibility ------------------
# Sits above the network shell: transport/protocol provide bytes and packets,
# while the session owns player entities, visibility and gameplay state.
file(GLOB_RECURSE REFRAIN_SESSION_SOURCES CONFIGURE_DEPENDS
     "${PROJECT_SOURCE_DIR}/src/session/*.cpp")
refrain_add_library(refrain-session ${REFRAIN_SESSION_SOURCES})
target_link_libraries(refrain-session PUBLIC refrain-kernel refrain-net
                                       refrain-sim)
add_library(Refrain::Session ALIAS refrain-session)

# --- mod host: loads built-in mods against the embedded archive ------------
# The host needs the data layer (RFSI/RFBT reader), so it is a separate library
# on top of kernel; the kernel itself stays data-free.
# src/mod sources are globbed, so a new file is compiled without editing this
# file (rfmod packaging, discovery/lock, provider wiring).
file(GLOB_RECURSE REFRAIN_MOD_HOST_SOURCES CONFIGURE_DEPENDS
     "${PROJECT_SOURCE_DIR}/src/mod/*.cpp")
refrain_add_library(refrain-mod-host ${REFRAIN_MOD_HOST_SOURCES})
# zstd: .rfmod tar.zst code includes <zstd.h> directly, so the dependency must
# be on this target (refrain-data keeps it PRIVATE and would not propagate the
# include directory on a runner without a system libzstd).
# libarchive: `.rfmod` tar read side (ustar/PAX/GNU), in-memory only. The CCI
# package is built with every compression filter off, so zstd decompression
# stays in our own bounded streaming stage. PRIVATE keeps <archive.h> out of
# the public headers.
target_link_libraries(refrain-mod-host PUBLIC refrain-kernel refrain-data
                                             PRIVATE refrain-contracts
                                                     zstd::libzstd_static
                                                     LibArchive::LibArchive)
# MinGW's libarchive uses BCryptGenRandom (Windows CNG); MSVC's import library
# pulls it in transitively, but the MinGW static archive needs bcrypt explicitly.
if(WIN32)
    target_link_libraries(refrain-mod-host PRIVATE bcrypt)
endif()
add_library(Refrain::ModHost ALIAS refrain-mod-host)

# --- host runtime API: sealed `refrain:host/core` adapter -------------------
# The adapter translates the generated C ABI table to the abstract host
# context. It deliberately depends on kernel/contracts only; the concrete
# context (service registry, config, builtin image) is supplied by the
# composition root, so tests and embedders can use a fake.
refrain_add_library(refrain-host src/host/core_api.cpp
                            src/host/platform_api.cpp
                            src/host/kernel_api.cpp
                            src/host/metadata_api.cpp)
target_link_libraries(refrain-host PUBLIC refrain-contracts refrain-kernel)
add_library(Refrain::Host ALIAS refrain-host)

# --- first-party mods (profile-selected) -----------------------------------
# The build profile (`profiles/<name>.toml`, cache REFRAIN_MOD_PROFILE) selects
# which first-party mods exist in this binary. Mod code lives under
# mods/<id>/src/; manifests/data stay in the builtin RFSI content image.
# REFR_MOD_STATIC registrars run during static initialization for the static
# part of the profile; mods listed under `dynamic` are built as shared modules
# instead (see the module targets below).
set(REFRAIN_STATIC_MOD_SOURCES "")
foreach(reform_id IN LISTS REFRAIN_RESOLVED_STATIC)
    file(GLOB reform_sources CONFIGURE_DEPENDS
         "${PROJECT_SOURCE_DIR}/mods/${reform_id}/src/*.cpp")
    list(APPEND REFRAIN_STATIC_MOD_SOURCES ${reform_sources})
endforeach()
if(NOT REFRAIN_STATIC_MOD_SOURCES)
    # A profile may contain only content mods (no code). Keep the object
    # library target valid with one empty translation unit.
    set(REFRAIN_STATIC_MOD_ANCHOR
        "${CMAKE_BINARY_DIR}/generated/static_mods_empty.cpp")
    file(WRITE "${REFRAIN_STATIC_MOD_ANCHOR}"
         "// Generated: this build profile contains no statically linked mod "
         "code.\n"
         "namespace refrain::generated {\n"
         "[[maybe_unused]] constexpr int static_mods_empty{0};\n"
         "}\n")
    set(REFRAIN_STATIC_MOD_SOURCES "${REFRAIN_STATIC_MOD_ANCHOR}")
endif()
# OBJECT library: static registrars (REFR_MOD_STATIC) run from static
# initializers, so the objects must be linked into every host binary even though
# no symbol from them is referenced directly. A STATIC archive would be dropped
# by the linker's --gc/needed-object heuristics.
add_library(refrain-first-party-mods OBJECT ${REFRAIN_STATIC_MOD_SOURCES})
target_include_directories(refrain-first-party-mods PUBLIC
                           $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>)
# The server runtime mod is a thin adapter over the in-process `app` API, so the
# static-mod object library needs `refrain-app`. No cycle: refrain-app only
# depends on kernel/data/world/sim/mod-host/schema/archive/script and never
# links the first-party mods.
target_link_libraries(refrain-first-party-mods PUBLIC refrain-kernel
                                                    refrain-contracts
                                                    refrain-mod-host
                                                    refrain-sim
                                                    refrain-app
                                                    refrain-server-runtime
                                                    refrain-permissions
                                                    refrain-protocol)
refrain_apply_warnings(refrain-first-party-mods)
add_library(Refrain::FirstPartyMods ALIAS refrain-first-party-mods)

# --- first-party dynamic mods ----------------------------------------------
# Host contracts travel by pointer, not by name. Only the module needs an
# exported entry. Apply the same policy to static profiles and test hosts.
function(refrain_limit_exports target surface)
    if(CMAKE_EXECUTABLE_FORMAT STREQUAL "ELF")
        set(map "${PROJECT_SOURCE_DIR}/cmake/${surface}.map")
        set(check "${PROJECT_SOURCE_DIR}/cmake/check_exports.cmake")
        target_link_options(${target} PRIVATE
                           "LINKER:--version-script=${map}"
                           $<$<STREQUAL:${surface},host>:LINKER:--export-dynamic>)
        set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${map}" "${check}")
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" "-DIMAGE=$<TARGET_FILE:${target}>"
                    "-DNM=${CMAKE_NM}" "-DSURFACE=${surface}"
                    "-DSANITIZER=${REFRAIN_SANITIZE}"
                    "-DGLOBAL_NEW=$<AND:$<BOOL:${REFRAIN_WITH_MIMALLOC}>,$<BOOL:${REFRAIN_MIMALLOC_OVERRIDE_NEW}>>"
                    -P "${check}"
            VERBATIM)
    endif()
endfunction()

if(REFRAIN_MOD_HAS_DYNAMIC)
    foreach(reform_id IN LISTS REFRAIN_RESOLVED_DYNAMIC)
        file(GLOB reform_sources CONFIGURE_DEPENDS
             "${PROJECT_SOURCE_DIR}/mods/${reform_id}/src/*.cpp")
        add_library(refrain-mod-${reform_id} MODULE ${reform_sources})
        set_target_properties(refrain-mod-${reform_id} PROPERTIES
                              PREFIX ""
                              OUTPUT_NAME "refrain-mod-${reform_id}"
                              SUFFIX ".so"
                              LIBRARY_OUTPUT_DIRECTORY
                              "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/modules")
        target_include_directories(refrain-mod-${reform_id} PRIVATE
                                   $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
                                   $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/sdk/generated/c>
                                   $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/sdk/generated/cpp>)
        target_compile_definitions(refrain-mod-${reform_id} PRIVATE
                                   REFR_MOD_DYNAMIC_BUILD=1)
        refrain_apply_warnings(refrain-mod-${reform_id})
        # The data provider owns its pack implementation. It must not import
        # any host implementation, even in builds without hidden visibility.
        # Resolve operators from the shared C++ runtime before scanning the
        # kernel archive. Pulling its replacement operators into the module
        # would bind deletes to a private heap instead of the process heap.
        if("stdc++" IN_LIST CMAKE_CXX_IMPLICIT_LINK_LIBRARIES)
            target_link_libraries(refrain-mod-${reform_id} PRIVATE stdc++)
        elseif("c++" IN_LIST CMAKE_CXX_IMPLICIT_LINK_LIBRARIES)
            target_link_libraries(refrain-mod-${reform_id} PRIVATE c++)
        endif()
        target_link_libraries(refrain-mod-${reform_id} PRIVATE refrain-data)
        target_link_options(refrain-mod-${reform_id} PRIVATE "LINKER:-z,defs")
        refrain_limit_exports(refrain-mod-${reform_id} module)
        # LTO cannot optimize across the dlopen boundary, and a cross-module
        # link-time pass is not worth the risk for a module whose pointers cross
        # the host ABI.
        set_property(TARGET refrain-mod-${reform_id} PROPERTY
                     INTERPROCEDURAL_OPTIMIZATION FALSE)
        list(APPEND REFRAIN_DYNAMIC_MODULE_TARGETS refrain-mod-${reform_id})
    endforeach()
endif()

# --- first-party script runtimes (mods, not kernel) -------------------------
# The WASM runtime is a first-party script module that provides the
# `refrain:script` contract. The kernel does not link wasmtime; hosts/tools that
# want script support link this target explicitly.
refrain_add_library(refrain-script-wasm
    src/script/wasm.cpp)
target_include_directories(refrain-script-wasm PUBLIC
                           $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>)
target_compile_definitions(refrain-script-wasm PUBLIC
                           REFRAIN_WITH_WASM=$<BOOL:${REFRAIN_WITH_WASM}>)
target_link_libraries(refrain-script-wasm PUBLIC refrain-kernel)
if(REFRAIN_WITH_WASM)
target_link_libraries(refrain-script-wasm PRIVATE refrain-data
                                                  wasmtime::wasmtime)
endif()
add_library(Refrain::ScriptWasm ALIAS refrain-script-wasm)

# --- first-party script mod loader providers -------------------------------
# The `wasm` and `lua` mod loader providers implement the instanced
# `refrain:mod.loader` service. They sit beside the script runtime instead of in
# the kernel or the mod host, so neither links wasmtime; the composition root
# registers them on the host before activation. The wasm loader reads guest
# modules through the installed-package receipt layer, hence the mod-host
# dependency.
refrain_add_library(refrain-script-loaders
    src/script/wasm_loader.cpp
    src/script/lua_loader.cpp)
target_link_libraries(refrain-script-loaders
    PUBLIC refrain-kernel refrain-script-wasm
    PRIVATE refrain-mod-host refrain-contracts)
add_library(Refrain::ScriptLoaders ALIAS refrain-script-loaders)

# --- application service layer ---------------------------------------------
# The command bodies shared by refrain-tools and refrain-server. Both mains
# only parse CLI arguments and call one app::*_service function.
file(GLOB REFRAIN_APP_SOURCES CONFIGURE_DEPENDS
     "${PROJECT_SOURCE_DIR}/src/app/*.cpp")
refrain_add_library(refrain-app ${REFRAIN_APP_SOURCES})
target_link_libraries(refrain-app PUBLIC refrain-kernel refrain-data
                                             refrain-world refrain-sim
                                             refrain-mod-host refrain-host
                                             refrain-schema refrain-archive
                                             refrain-net
                                             refrain-script-wasm
                                             refrain-script-loaders)
add_library(Refrain::App ALIAS refrain-app)

# --- headless server runtime ------------------------------------------------
# The tick loop, console and watchdog live above the shared app services: the
# runtime consumes them, tools never link this target.
file(GLOB REFRAIN_SERVER_RUNTIME_SOURCES CONFIGURE_DEPENDS
     "${PROJECT_SOURCE_DIR}/src/server/*.cpp")
refrain_add_library(refrain-server-runtime ${REFRAIN_SERVER_RUNTIME_SOURCES})
# The command layer administers the built-in permission resolver through the
# host-side `permissions::admin` interface and its policy helpers; the runtime
# still receives the provider itself from the composition root.
target_link_libraries(refrain-server-runtime PUBLIC refrain-app refrain-net
                                       refrain-protocol
                                       refrain-session refrain-worldgen
                                       refrain-command refrain-permissions)
add_library(Refrain::ServerRuntime ALIAS refrain-server-runtime)

# --- tools -----------------------------------------------------------------
add_executable(refrain-tools src/main/tools.cpp)
target_link_libraries(refrain-tools PRIVATE refrain-app refrain-net
                                        refrain-first-party-mods CLI11::CLI11)
refrain_apply_warnings(refrain-tools)
refrain_limit_exports(refrain-tools host)
if(REFRAIN_MOD_HAS_DYNAMIC)
    add_dependencies(refrain-tools ${REFRAIN_DYNAMIC_MODULE_TARGETS})
endif()

# --- built-in content image ------------------------------------------------
# One deterministic RFSI v1 image with every built-in mod's manifest/data/
# assets/scripts is generated at build time and embedded into the host.
# Built-in mod code is statically linked (refrain/tools +
# kernel/static_mod.hpp); the image is data only. Source of truth:
# mods/<id>/manifest.toml.
file(GLOB_RECURSE REFRAIN_MOD_TREE_FILES CONFIGURE_DEPENDS
     "${PROJECT_SOURCE_DIR}/mods/*")
set(REFRAIN_BUILTIN_IMAGE "${CMAKE_BINARY_DIR}/generated/builtin.image")
set(REFRAIN_BUILTIN_CPP "${CMAKE_BINARY_DIR}/generated/builtin_image.cpp")
# Cross builds cannot execute the target-platform `refrain-tools`. The image is
# host-independent data, so a host tool may generate it; the target executable
# still embeds the same deterministic bytes.
if(NOT DEFINED REFRAIN_HOST_TOOLS)
    set(REFRAIN_HOST_TOOLS "")
endif()
if(CMAKE_CROSSCOMPILING)
    if(NOT REFRAIN_HOST_TOOLS)
        message(FATAL_ERROR
            "Cross builds need -DREFRAIN_HOST_TOOLS=<path to a native "
            "refrain-tools> to generate ${REFRAIN_BUILTIN_IMAGE}")
    endif()
    if(NOT EXISTS "${REFRAIN_HOST_TOOLS}")
        message(FATAL_ERROR
            "REFRAIN_HOST_TOOLS '${REFRAIN_HOST_TOOLS}' does not exist")
    endif()
    set(REFRAIN_BUILTIN_COMMAND "${REFRAIN_HOST_TOOLS}")
    set(REFRAIN_BUILTIN_DEPENDS ${REFRAIN_MOD_TREE_FILES})
else()
    set(REFRAIN_BUILTIN_COMMAND $<TARGET_FILE:refrain-tools>)
    set(REFRAIN_BUILTIN_DEPENDS refrain-tools ${REFRAIN_MOD_TREE_FILES})
endif()
# The image contains exactly the mods the profile builds: the same resolved
# list drives the compiled sources, this image and the default gamepack. Passing
# the ids one by one (instead of re-scanning every mods/* directory) keeps the
# image from silently drifting ahead of the code.
set(REFRAIN_BUILTIN_MOD_ARGS "")
foreach(reform_id IN LISTS REFRAIN_RESOLVED_MODS)
    list(APPEND REFRAIN_BUILTIN_MOD_ARGS --mod "${reform_id}")
endforeach()
add_custom_command(
    OUTPUT "${REFRAIN_BUILTIN_IMAGE}" "${REFRAIN_BUILTIN_CPP}"
    COMMAND "${REFRAIN_BUILTIN_COMMAND}" builtin image
            --mods "${PROJECT_SOURCE_DIR}/mods"
            ${REFRAIN_BUILTIN_MOD_ARGS}
            -o "${REFRAIN_BUILTIN_IMAGE}"
            --emit-cpp "${REFRAIN_BUILTIN_CPP}"
    DEPENDS ${REFRAIN_BUILTIN_DEPENDS} "${REFRAIN_RESOLVED_PROFILE_TOML}"
    COMMENT "[Refrain] building the built-in content image (builtin.image, profile ${REFRAIN_MOD_PROFILE_NAME})"
    VERBATIM)
refrain_add_library(refrain-builtin "${REFRAIN_BUILTIN_CPP}")
add_library(Refrain::Builtin ALIAS refrain-builtin)

# --- server ----------------------------------------------------------------
if(REFRAIN_BUILD_SERVER)
    add_executable(refrain-server src/main/server.cpp)
    target_link_libraries(refrain-server PRIVATE refrain-app refrain-builtin
                                               refrain-first-party-mods
                                               refrain-server-runtime
                                               CLI11::CLI11)
    refrain_apply_warnings(refrain-server)
    refrain_limit_exports(refrain-server host)
    if(REFRAIN_MOD_HAS_DYNAMIC)
        add_dependencies(refrain-server ${REFRAIN_DYNAMIC_MODULE_TARGETS})
    endif()
endif()

# Crashpad's handler is a separate executable: stage it next to the binaries
# that start it. The server discovers the handler from its own directory (the
# same relative layout the release archive ships), and the crash smoke test in
# `refrain-tools` finds it the same way, so neither depends on a build-time
# Conan path.
if(REFRAIN_WITH_CRASHPAD)
    foreach(_refrain_crashpad_consumer refrain-tools refrain-server)
        if(TARGET ${_refrain_crashpad_consumer})
            add_custom_command(
                TARGET ${_refrain_crashpad_consumer} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                        $<TARGET_FILE:crashpad::crashpad_handler>
                        "$<TARGET_FILE_DIR:${_refrain_crashpad_consumer}>"
                COMMENT
                    "Staging crashpad_handler next to ${_refrain_crashpad_consumer}"
            )
        endif()
    endforeach()
endif()

# --- tests -----------------------------------------------------------------
if(REFRAIN_BUILD_TESTS)
    enable_testing()
    # External native mod fixture: a real shared library the loader test can
    # open. It is built as part of the test target's dependency graph.
    add_library(refrain-test-external-mod MODULE
                test/fixtures/external_mod.cpp)
    target_link_libraries(refrain-test-external-mod PRIVATE refrain-contracts)
    refrain_apply_warnings(refrain-test-external-mod)
    # First-party module fixture: the registration macro compiled in dynamic
    # mode, exporting the module descriptor the app loader reads. It links no
    # project library; the factory needs none.
    add_library(refrain-test-dynamic-mod MODULE
                test/fixtures/dynamic_mod.cpp)
    target_include_directories(refrain-test-dynamic-mod PRIVATE
                               "${PROJECT_SOURCE_DIR}/include"
                               "${PROJECT_SOURCE_DIR}/sdk/generated/c"
                               "${PROJECT_SOURCE_DIR}/sdk/generated/cpp")
    target_compile_definitions(refrain-test-dynamic-mod PRIVATE
                               REFR_MOD_DYNAMIC_BUILD=1)
    refrain_apply_warnings(refrain-test-dynamic-mod)
    refrain_limit_exports(refrain-test-dynamic-mod module)
    set_target_properties(refrain-test-dynamic-mod PROPERTIES
                          PREFIX ""
                          SUFFIX ".so"
                          INTERPROCEDURAL_OPTIMIZATION FALSE
                          LIBRARY_OUTPUT_DIRECTORY
                          "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/modules")
    set(REFRAIN_TEST_COMMON_INCLUDES
        "${PROJECT_SOURCE_DIR}/test"
        "${PROJECT_SOURCE_DIR}/src")
    set(REFRAIN_TEST_COMMON_LIBS
        libzip::zip LZ4::lz4_static xxHash::xxhash
        Boost::ut glaze::glaze EnTT::EnTT zstd::libzstd_static
        # the vendored-package test calls <zlib.h> directly
        ZLIB::ZLIB
        # test-only OpenSSL EVP digests pin the compatibility hash
        # implementations to an independent reference; the kernel stays
        # dependency-free
        openssl::openssl)
    if(REFRAIN_WITH_MIMALLOC)
        # Tests assert the global operator new/delete override is live via
        # mi_is_in_heap_region(), so they need the mimalloc headers/lib too.
        list(APPEND REFRAIN_TEST_COMMON_LIBS mimalloc-static)
    endif()
    set(REFRAIN_TEST_COMMON_DEFS
        REFRAIN_MOD_HAS_DYNAMIC=$<BOOL:${REFRAIN_MOD_HAS_DYNAMIC}>)
    # Minimal project link surface for each test group. Every entry is the
    # smallest set of direct targets whose public dependency closure covers
    # the group's declared includes and runtime symbols; the include-layer
    # guard rejects both missing and undeclared extra project targets.
    set(REFRAIN_TEST_GROUP_LIBS_main refrain-kernel)
    set(REFRAIN_TEST_GROUP_LIBS_data refrain-sim)
    set(REFRAIN_TEST_GROUP_LIBS_misc refrain-builtin refrain-server-runtime
                                     refrain-first-party-mods)
    set(REFRAIN_TEST_GROUP_LIBS_mod refrain-builtin refrain-server-runtime
                                    refrain-first-party-mods)
    set(REFRAIN_TEST_GROUP_LIBS_net refrain-server-runtime)
    set(REFRAIN_TEST_GROUP_LIBS_server refrain-builtin refrain-server-runtime
                                       refrain-first-party-mods)
    set(REFRAIN_TEST_GROUP_LIBS_server-reload-chunk refrain-server-runtime)
    set(REFRAIN_TEST_GROUP_LIBS_server-reload-spawn refrain-server-runtime)
    set(REFRAIN_TEST_GROUP_LIBS_sim-core refrain-server-runtime)
    set(REFRAIN_TEST_GROUP_LIBS_world refrain-app)
    set(REFRAIN_TEST_GROUP_LIBS_worldgen-generator refrain-world)
    set(REFRAIN_TEST_GROUP_LIBS_worldgen-parallel refrain-worldgen)
    set(REFRAIN_TEST_GROUP_LIBS_worldgen-rest refrain-world)
    set(REFRAIN_TEST_GROUP_LIBS_worldgen-tile refrain-worldgen)
    # Pass the same roots through CTest's environment instead of quoting them
    # into compile definitions, so test objects are ccache-reusable across
    # linked worktrees. Direct binary runs derive the roots at runtime.
    set(REFRAIN_TEST_RUNTIME_ENV
        "REFRAIN_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
        "REFRAIN_BUILD_DIR=${CMAKE_BINARY_DIR}"
        "REFRAIN_TEST_EXTERNAL_MOD=$<TARGET_FILE:refrain-test-external-mod>"
        "REFRAIN_TEST_DYNAMIC_MOD=$<TARGET_FILE:refrain-test-dynamic-mod>")
    function(refrain_configure_test_target target group)
        target_include_directories(${target} PRIVATE ${REFRAIN_TEST_COMMON_INCLUDES})
        target_compile_definitions(${target} PRIVATE ${REFRAIN_TEST_COMMON_DEFS})
        target_link_libraries(${target} PRIVATE ${REFRAIN_TEST_COMMON_LIBS}
                              ${REFRAIN_TEST_GROUP_LIBS_${group}})
        refrain_apply_warnings(${target})
    endfunction()
    function(refrain_test_sources_in_dir out_var dir)
        file(GLOB_RECURSE sources CONFIGURE_DEPENDS
             "${PROJECT_SOURCE_DIR}/test/${dir}/*.cpp")
        set(${out_var} ${sources} PARENT_SCOPE)
    endfunction()
    # Every source file is compiled exactly once into an object library. The
    # groups are balanced by measured wall time so parallel CTest finishes
    # close to the slowest single group rather than the sum of all suites.
    function(refrain_add_test_group name)
        if(NOT ARGN)
            message(FATAL_ERROR "empty test group: ${name}")
        endif()
        set(object_target "refrain-test-objects-${name}")
        add_library(${object_target} OBJECT ${ARGN})
        refrain_configure_test_target(${object_target} ${name})
        # Every test translation unit must see the same Boost.UT runner
        # specialization and the runtime path macros before any suite
        # registers itself.
        if(MSVC)
            target_compile_options(${object_target} PRIVATE
                                   "/FI${PROJECT_SOURCE_DIR}/test/support/test_profile.hpp")
        else()
            target_compile_options(${object_target} PRIVATE
                                   -include
                                   "${PROJECT_SOURCE_DIR}/test/support/test_profile.hpp")
        endif()
        set_property(GLOBAL APPEND PROPERTY REFRAIN_TEST_GROUP_NAMES "${name}")
    endfunction()
    # The path helper is linked into every test executable through the main
    # object group, so it is excluded from the misc source glob below.
    set(REFRAIN_TEST_PATHS_SOURCE
        "${PROJECT_SOURCE_DIR}/test/support/test_paths.cpp")
    refrain_add_test_group(main "${PROJECT_SOURCE_DIR}/test/main.cpp"
                                "${REFRAIN_TEST_PATHS_SOURCE}")
    refrain_test_sources_in_dir(worldgen_sources worldgen)
    refrain_test_sources_in_dir(server_sources server)
    refrain_test_sources_in_dir(mod_sources mod)
    refrain_test_sources_in_dir(net_sources net)
    refrain_test_sources_in_dir(data_sources data)
    refrain_test_sources_in_dir(sim_sources sim)
    refrain_test_sources_in_dir(core_sources core)
    refrain_test_sources_in_dir(world_sources world)
    refrain_test_sources_in_dir(schema_sources schema)
    refrain_test_sources_in_dir(permissions_sources permissions)
    refrain_test_sources_in_dir(platform_sources platform)
    refrain_test_sources_in_dir(command_sources command)
    refrain_test_sources_in_dir(host_sources host)
    refrain_test_sources_in_dir(app_sources app)
    refrain_test_sources_in_dir(reflect_sources reflect)
    refrain_test_sources_in_dir(kernel_sources kernel)
    refrain_test_sources_in_dir(session_sources session)
    refrain_test_sources_in_dir(script_sources script)
    refrain_test_sources_in_dir(fixtures_sources fixtures)
    refrain_test_sources_in_dir(support_sources support)
    list(REMOVE_ITEM support_sources "${REFRAIN_TEST_PATHS_SOURCE}")
    refrain_test_sources_in_dir(protocol_sources protocol)
    refrain_test_sources_in_dir(contracts_sources contracts)
    refrain_test_sources_in_dir(archive_sources archive)
    set(misc_sources ${schema_sources} ${permissions_sources}
        ${platform_sources} ${command_sources} ${host_sources} ${app_sources}
        ${reflect_sources} ${kernel_sources} ${session_sources}
        ${script_sources} ${fixtures_sources} ${support_sources}
        ${protocol_sources} ${contracts_sources} ${archive_sources})
    # The content-backed reload suites and the heaviest world generation files
    # dominate wall time, so each sits in its own group and can overlap with
    # the others under `ctest --parallel`.
    set(reload_chunk_sources
        "${PROJECT_SOURCE_DIR}/test/server/test_chunk_generation_reload.cpp")
    set(reload_spawn_sources
        "${PROJECT_SOURCE_DIR}/test/server/test_spawn_generation_reload.cpp")
    list(REMOVE_ITEM server_sources ${reload_chunk_sources}
         ${reload_spawn_sources})
    set(worldgen_tile_sources
        "${PROJECT_SOURCE_DIR}/test/worldgen/test_tile_decoration.cpp")
    list(REMOVE_ITEM worldgen_sources ${worldgen_tile_sources})
    set(worldgen_generator_sources
        "${PROJECT_SOURCE_DIR}/test/worldgen/test_chunk_generator.cpp"
        "${PROJECT_SOURCE_DIR}/test/worldgen/test_generation_data.cpp"
        "${PROJECT_SOURCE_DIR}/test/worldgen/test_chunk_status_pipeline.cpp"
        "${PROJECT_SOURCE_DIR}/test/worldgen/test_feature_coverage.cpp"
        "${PROJECT_SOURCE_DIR}/test/worldgen/test_biome_ties.cpp"
        "${PROJECT_SOURCE_DIR}/test/worldgen/test_proto_bridge.cpp")
    list(REMOVE_ITEM worldgen_sources ${worldgen_generator_sources})
    set(worldgen_parallel_sources
        "${PROJECT_SOURCE_DIR}/test/worldgen/test_parallel_generation.cpp")
    list(REMOVE_ITEM worldgen_sources ${worldgen_parallel_sources})
    refrain_add_test_group(server-reload-chunk ${reload_chunk_sources})
    refrain_add_test_group(server-reload-spawn ${reload_spawn_sources})
    refrain_add_test_group(worldgen-tile ${worldgen_tile_sources})
    refrain_add_test_group(worldgen-generator ${worldgen_generator_sources})
    refrain_add_test_group(worldgen-parallel ${worldgen_parallel_sources})
    refrain_add_test_group(worldgen-rest ${worldgen_sources})
    refrain_add_test_group(server ${server_sources})
    refrain_add_test_group(mod ${mod_sources})
    refrain_add_test_group(net ${net_sources})
    refrain_add_test_group(data ${data_sources})
    refrain_add_test_group(sim-core ${sim_sources} ${core_sources})
    refrain_add_test_group(world ${world_sources})
    refrain_add_test_group(misc ${misc_sources})
    get_property(REFRAIN_TEST_GROUP_NAMES GLOBAL PROPERTY REFRAIN_TEST_GROUP_NAMES)
    set(REFRAIN_TEST_ALL_OBJECTS "$<TARGET_OBJECTS:refrain-test-objects-main>")
    foreach(group IN LISTS REFRAIN_TEST_GROUP_NAMES)
        if(group STREQUAL "main")
            continue()
        endif()
        add_executable(refrain-tests-${group}
                       $<TARGET_OBJECTS:refrain-test-objects-${group}>
                       $<TARGET_OBJECTS:refrain-test-objects-main>)
        refrain_configure_test_target(refrain-tests-${group} ${group})
        if(group STREQUAL "misc" OR group STREQUAL "mod")
            refrain_limit_exports(refrain-tests-${group} host)
        endif()
        add_dependencies(refrain-tests-${group} refrain-test-external-mod
                         refrain-test-dynamic-mod)
        add_test(NAME refrain-tests-${group} COMMAND refrain-tests-${group})
        set_tests_properties(refrain-tests-${group} PROPERTIES
                             ENVIRONMENT "${REFRAIN_TEST_RUNTIME_ENV}")
        list(APPEND REFRAIN_TEST_ALL_OBJECTS
             "$<TARGET_OBJECTS:refrain-test-objects-${group}>")
    endforeach()
    # Keep the historical single-process binary for direct invocations,
    # coverage, repeat runs and debug configurations.
    add_executable(refrain-tests ${REFRAIN_TEST_ALL_OBJECTS})
    set(REFRAIN_TEST_MONOLITHIC_LIBS ${REFRAIN_TEST_GROUP_LIBS_main})
    foreach(group IN LISTS REFRAIN_TEST_GROUP_NAMES)
        list(APPEND REFRAIN_TEST_MONOLITHIC_LIBS ${REFRAIN_TEST_GROUP_LIBS_${group}})
    endforeach()
    list(REMOVE_DUPLICATES REFRAIN_TEST_MONOLITHIC_LIBS)
    set(REFRAIN_TEST_GROUP_LIBS_all ${REFRAIN_TEST_MONOLITHIC_LIBS})
    refrain_configure_test_target(refrain-tests all)
    refrain_limit_exports(refrain-tests host)
    add_dependencies(refrain-tests refrain-test-external-mod
                     refrain-test-dynamic-mod)
endif()

# --- benchmarks ------------------------------------------------------------
if(REFRAIN_BUILD_BENCH)
    file(GLOB_RECURSE REFRAIN_BENCH_SOURCES CONFIGURE_DEPENDS
         "${PROJECT_SOURCE_DIR}/bench/src/*.cpp")
    add_executable(refrain-bench ${REFRAIN_BENCH_SOURCES})
    target_include_directories(refrain-bench PRIVATE
                               "${PROJECT_SOURCE_DIR}/bench/include"
                               "${PROJECT_SOURCE_DIR}/src")
    target_link_libraries(refrain-bench PRIVATE refrain-kernel
                          refrain-contracts refrain-world refrain-sim
                          refrain-worldgen refrain-data
                          refrain-server-runtime benchmark::benchmark_main
                          EnTT::EnTT)
    refrain_apply_warnings(refrain-bench)

    # Runtime generator benchmark: a standalone executable because it reports
    # per-scenario tail latency and resident memory, which the Google Benchmark
    # reporters do not. It skips itself when the datapack root is unset.
    add_executable(refrain-bench-runtime
                   "${PROJECT_SOURCE_DIR}/bench/runtime/bench_chunk_generator.cpp")
    target_link_libraries(refrain-bench-runtime PRIVATE refrain-worldgen
                          refrain-data refrain-kernel fmt::fmt)
    refrain_apply_warnings(refrain-bench-runtime)

    # Light engine benchmark: a standalone executable because it reports the
    # engine's own counters (initial light nodes and wall time, edit nodes and
    # wall time, queue peak) rather than Google Benchmark timings. It skips
    # itself when the datapack root or the content table container is absent.
    add_executable(refrain-bench-light
                   "${PROJECT_SOURCE_DIR}/bench/runtime/bench_light.cpp")
    target_link_libraries(refrain-bench-light PRIVATE refrain-sim refrain-world
                          refrain-worldgen refrain-data refrain-kernel
                          fmt::fmt)
    refrain_apply_warnings(refrain-bench-light)

    # Chunk packet encoding benchmark: generates deterministic columns once,
    # then times `encode_full_chunk` and reports a digest of the encoded bytes
    # so a before/after comparison can prove byte-identical output.
    add_executable(refrain-bench-chunk-packet
                   "${PROJECT_SOURCE_DIR}/bench/runtime/bench_chunk_packet.cpp")
    target_link_libraries(refrain-bench-chunk-packet PRIVATE
                          refrain-server-runtime refrain-sim refrain-world
                          refrain-worldgen refrain-data refrain-kernel
                          fmt::fmt)
    refrain_apply_warnings(refrain-bench-chunk-packet)

    # Library-comparison benchmarks: the sources are optional and live outside
    # this tree, so the target exists only when the option is enabled and
    # REFRAIN_BENCH_VARIANTS_DIR actually contains sources.
    if(REFRAIN_BUILD_BENCH_VARIANTS)
        if(NOT DEFINED REFRAIN_BENCH_VARIANTS_DIR)
            set(REFRAIN_BENCH_VARIANTS_DIR
                "${PROJECT_SOURCE_DIR}/bench/variants"
                CACHE PATH
                "Directory with the optional library-comparison benchmark sources")
        endif()
        file(GLOB REFRAIN_BENCH_VARIANT_SOURCES CONFIGURE_DEPENDS
             "${REFRAIN_BENCH_VARIANTS_DIR}/*.cpp")
        if(REFRAIN_BENCH_VARIANT_SOURCES)
            add_executable(refrain-bench-variants ${REFRAIN_BENCH_VARIANT_SOURCES})
            target_include_directories(refrain-bench-variants PRIVATE
                                       "${PROJECT_SOURCE_DIR}/bench/include")
            # This target includes <glaze/...> directly, so it needs the
            # dependency explicitly because refrain-kernel keeps glaze PRIVATE.
            target_link_libraries(refrain-bench-variants PRIVATE refrain-kernel
                                  benchmark::benchmark_main ZLIB::ZLIB
                                  glaze::glaze)
            if(REFRAIN_WITH_MIMALLOC)
                target_link_libraries(refrain-bench-variants PRIVATE
                                      mimalloc-static)
            endif()
            refrain_apply_warnings(refrain-bench-variants)
        else()
            message(STATUS "[Refrain] no library-comparison benchmark sources in "
                           "${REFRAIN_BENCH_VARIANTS_DIR}; "
                           "refrain-bench-variants is skipped")
        endif()
    endif()
endif()

# --- fuzz (opt-in, Clang only) --------------------------------------------
# The NBT and JSON harnesses are optional and may live outside this tree; point
# REFRAIN_FUZZ_SOURCE_DIR at them when fuzzing locally.
if(REFRAIN_BUILD_FUZZ)
    if(NOT DEFINED REFRAIN_FUZZ_SOURCE_DIR)
        set(REFRAIN_FUZZ_SOURCE_DIR "${PROJECT_SOURCE_DIR}/fuzz" CACHE PATH
            "Directory with the libFuzzer harness sources")
    endif()
    if(EXISTS "${REFRAIN_FUZZ_SOURCE_DIR}/fuzz_nbt.cpp"
       AND EXISTS "${REFRAIN_FUZZ_SOURCE_DIR}/fuzz_json.cpp")
        foreach(fuzz_name nbt json)
            add_executable(refrain-fuzz-${fuzz_name}
                           "${REFRAIN_FUZZ_SOURCE_DIR}/fuzz_${fuzz_name}.cpp")
            target_link_libraries(refrain-fuzz-${fuzz_name}
                                  PRIVATE refrain-data glaze::glaze)
            target_include_directories(refrain-fuzz-${fuzz_name}
                                       PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
            target_compile_options(refrain-fuzz-${fuzz_name}
                                   PRIVATE -fsanitize=fuzzer,address
                                           -fno-omit-frame-pointer)
            target_link_options(refrain-fuzz-${fuzz_name}
                                PRIVATE -fsanitize=fuzzer,address)
            refrain_apply_warnings(refrain-fuzz-${fuzz_name})
        endforeach()
    else()
        message(STATUS "[Refrain] no libFuzzer harnesses in "
                       "${REFRAIN_FUZZ_SOURCE_DIR}; NBT and JSON targets are "
                       "skipped")
    endif()
endif()

# --- install ---------------------------------------------------------------
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
install(TARGETS refrain-kernel refrain-platform
        RUNTIME DESTINATION bin
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
# The header-only contracts target is the public SDK surface: install it with
# an export set so consumers can `find_package(Refrain)`.
install(TARGETS refrain-contracts EXPORT RefrainContractsTargets
        INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(TARGETS refrain-tools RUNTIME DESTINATION bin)
if(REFRAIN_BUILD_SERVER)
    install(TARGETS refrain-server RUNTIME DESTINATION bin)
endif()
install(DIRECTORY include/refrain include/montage
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
# Generated C/C++ contract headers are part of the SDK; their internal include
# roots (`refrain/contracts/...`) merge into the include directory.
install(DIRECTORY sdk/generated/c/refrain
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY sdk/generated/cpp/refrain
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

install(EXPORT RefrainContractsTargets
        FILE RefrainContractsTargets.cmake
        NAMESPACE Refrain::
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Refrain)
configure_package_config_file(
    cmake/RefrainConfig.cmake.in
    "${CMAKE_BINARY_DIR}/RefrainConfig.cmake"
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Refrain)
# The package version is the release version, not just the numeric project
# components: a 0.1.0-alpha build must not present itself to find_package() as
# the final 0.1.0 package. The basic version file handles the pre-release
# suffix because the check and the comparison in it are string operations.
write_basic_package_version_file(
    "${CMAKE_BINARY_DIR}/RefrainConfigVersion.cmake"
    VERSION ${REFRAIN_VERSION}
    COMPATIBILITY SameMajorVersion)
install(FILES "${CMAKE_BINARY_DIR}/RefrainConfig.cmake"
              "${CMAKE_BINARY_DIR}/RefrainConfigVersion.cmake"
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Refrain)

message(STATUS "[Refrain] mod profile: ${REFRAIN_MOD_PROFILE_NAME} "
               "(${reform_mod_count} mods, ${reform_dynamic_count} dynamic, "
               "link ${REFRAIN_MOD_LINK_MODE}) build ${REFRAIN_MOD_BUILD_ID}")
message(STATUS "[Refrain] version: ${REFRAIN_VERSION} ${REFRAIN_BRANCH}:${REFRAIN_COMMIT}")
message(STATUS "[Refrain] crashpad=${REFRAIN_WITH_CRASHPAD} wasm=${REFRAIN_WITH_WASM} "
               "reflection=${REFRAIN_USE_REFLECTION} "
               "mimalloc=${REFRAIN_WITH_MIMALLOC} "
               "global-new=${REFRAIN_MIMALLOC_OVERRIDE_NEW} "
               "tests=${REFRAIN_BUILD_TESTS} bench=${REFRAIN_BUILD_BENCH} "
               "bench-variants=${REFRAIN_BUILD_BENCH_VARIANTS}")
