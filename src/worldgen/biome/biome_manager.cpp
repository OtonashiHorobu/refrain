// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/worldgen/biome/biome_manager.hpp>

#include <refrain/core/hash.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

namespace refrain::worldgen {

namespace {

auto next_random(jlong value, jlong addend) noexcept -> jlong {
    // LinearCongruentialGenerator.next: wrapping signed arithmetic.
    const auto product = static_cast<jlong>(static_cast<std::uint64_t>(value) *
                                                6364136223846793005ULL +
                                            1442695040888963407ULL);
    const auto mixed = static_cast<jlong>(static_cast<std::uint64_t>(value) *
                                          static_cast<std::uint64_t>(product));
    return static_cast<jlong>(static_cast<std::uint64_t>(mixed) +
                              static_cast<std::uint64_t>(addend));
}

auto get_fiddle(jlong value) noexcept -> double {
    const auto uniform =
        static_cast<double>(floor_mod(value >> 24, jlong{1024})) / 1024.0;
    return (uniform - 0.5) * 0.9;
}

auto get_fiddled_distance(jlong seed, jint x, jint y, jint z, double distance_x,
                          double distance_y, double distance_z) noexcept
    -> double {
    auto value = next_random(seed, x);
    value = next_random(value, y);
    value = next_random(value, z);
    value = next_random(value, x);
    value = next_random(value, y);
    value = next_random(value, z);
    const double fiddle_x = get_fiddle(value);
    value = next_random(value, seed);
    const double fiddle_y = get_fiddle(value);
    value = next_random(value, seed);
    const double fiddle_z = get_fiddle(value);
    const double dx = distance_x + fiddle_x;
    const double dy = distance_y + fiddle_y;
    const double dz = distance_z + fiddle_z;
    // Java adds the three squares in z, y, x order; the order is observable
    // when two corners are nearly equidistant.
    return dz * dz + dy * dy + dx * dx;
}

} // namespace

auto biome_manager::obfuscate_seed(jlong seed) -> jlong {
    // Java-compatible deterministic seed obfuscation, not an integrity or
    // authentication check: the input is a public world seed.
    std::array<std::byte, 8> bytes{};
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        bytes[i] = static_cast<std::byte>(
            (static_cast<std::uint64_t>(seed) >> (i * 8U)) & 0xFFU);
    }
    const auto digest = core::hash::sha256(std::span<const std::byte>{bytes});
    // The reference reads the first eight digest bytes as a little-endian
    // long.
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < 8U; ++i) {
        value |=
            static_cast<std::uint64_t>(std::to_integer<std::uint8_t>(digest[i]))
            << (i * 8U);
    }
    return static_cast<jlong>(value);
}

auto biome_manager::get_biome(jint x, jint y, jint z) -> std::uint16_t {
    const jint abs_x = x - 2;
    const jint abs_y = y - 2;
    const jint abs_z = z - 2;
    const jint parent_x = abs_x >> 2;
    const jint parent_y = abs_y >> 2;
    const jint parent_z = abs_z >> 2;
    const double fract_x = static_cast<double>(abs_x & 3) / 4.0;
    const double fract_y = static_cast<double>(abs_y & 3) / 4.0;
    const double fract_z = static_cast<double>(abs_z & 3) / 4.0;
    jint minimum_index = 0;
    double minimum_distance = std::numeric_limits<double>::infinity();

    for (jint i = 0; i < 8; ++i) {
        const bool even_x = (i & 4) == 0;
        const bool even_y = (i & 2) == 0;
        const bool even_z = (i & 1) == 0;
        const jint corner_x = even_x ? parent_x : parent_x + 1;
        const jint corner_y = even_y ? parent_y : parent_y + 1;
        const jint corner_z = even_z ? parent_z : parent_z + 1;
        const double distance_x = even_x ? fract_x : fract_x - 1.0;
        const double distance_y = even_y ? fract_y : fract_y - 1.0;
        const double distance_z = even_z ? fract_z : fract_z - 1.0;
        const double distance =
            get_fiddled_distance(biome_zoom_seed_, corner_x, corner_y, corner_z,
                                 distance_x, distance_y, distance_z);
        if (minimum_distance > distance) {
            minimum_index = i;
            minimum_distance = distance;
        }
    }

    const jint biome_x = (minimum_index & 4) == 0 ? parent_x : parent_x + 1;
    const jint biome_y = (minimum_index & 2) == 0 ? parent_y : parent_y + 1;
    const jint biome_z = (minimum_index & 1) == 0 ? parent_z : parent_z + 1;
    return resolver_->get_noise_biome(biome_x, biome_y, biome_z);
}

} // namespace refrain::worldgen
