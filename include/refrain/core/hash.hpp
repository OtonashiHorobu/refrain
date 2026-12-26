// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// Shared deterministic hash primitives used by simulation, world generation,
// data containers, event dispatch and network helpers.
//
// MD5 (RFC 1321) and SHA-256 (FIPS 180-4) are compatibility-only deterministic
// derivations that reproduce Java-compatible world generation, biome seed
// obfuscation and offline player UUID calculations. They are never integrity,
// authentication or secret-storage primitives, and no new security use of MD5
// or SHA-1 may be introduced here or at a call site. New security features use
// OpenSSL EVP, BLAKE3 or libsodium; the SHA-1 helper in `refrain::net` exists
// only because the Minecraft online-mode login protocol fixes that algorithm.
// These functions stay self-contained so every library target shares one
// implementation without depending on a crypto backend.
//
// 64-bit FNV-1a is a non-cryptographic deterministic mixer, never a security
// primitive. It uses the canonical offset basis and prime; a truncated basis
// produces different values for the same input and is never used.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>

namespace refrain::core::hash {

/// Canonical 64-bit FNV-1a offset basis (0xcbf29ce484222325).
inline constexpr std::uint64_t fnv_offset_basis{14695981039346656037ULL};

/// 64-bit FNV-1a prime (0x100000001b3).
inline constexpr std::uint64_t fnv_prime{1099511628211ULL};

/// Non-cryptographic FNV-1a over `bytes`, starting from `state`.
///
/// Passing the result of one call as the state of the next lets callers hash a
/// sequence of fields with one algorithm instead of concatenating buffers.
[[nodiscard]] constexpr auto
fnv1a_64(std::span<const std::byte> bytes,
         std::uint64_t state = fnv_offset_basis) noexcept -> std::uint64_t {
    for (const std::byte byte : bytes) {
        state ^= std::to_integer<std::uint64_t>(byte);
        state *= fnv_prime;
    }
    return state;
}

/// Non-cryptographic FNV-1a over the raw bytes of `text`, starting from
/// `state`.
[[nodiscard]] constexpr auto
fnv1a_64(std::string_view text, std::uint64_t state = fnv_offset_basis) noexcept
    -> std::uint64_t {
    for (const char character : text) {
        state ^=
            static_cast<std::uint64_t>(static_cast<unsigned char>(character));
        state *= fnv_prime;
    }
    return state;
}

/// Non-cryptographic FNV-1a over the eight little-endian bytes of `value`,
/// starting from `state`.
[[nodiscard]] constexpr auto
fnv1a_64_le(std::uint64_t value,
            std::uint64_t state = fnv_offset_basis) noexcept -> std::uint64_t {
    for (unsigned shift{0}; shift < 64U; shift += 8U) {
        state ^= (value >> shift) & 0xFFU;
        state *= fnv_prime;
    }
    return state;
}

namespace detail {

inline constexpr std::array<std::uint32_t, 64> md5_shift{
    7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
    5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20,
    4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
    6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21,
};

inline constexpr std::array<std::uint32_t, 64> md5_table{
    0xd76aa478U, 0xe8c7b756U, 0x242070dbU, 0xc1bdceeeU, 0xf57c0fafU,
    0x4787c62aU, 0xa8304613U, 0xfd469501U, 0x698098d8U, 0x8b44f7afU,
    0xffff5bb1U, 0x895cd7beU, 0x6b901122U, 0xfd987193U, 0xa679438eU,
    0x49b40821U, 0xf61e2562U, 0xc040b340U, 0x265e5a51U, 0xe9b6c7aaU,
    0xd62f105dU, 0x02441453U, 0xd8a1e681U, 0xe7d3fbc8U, 0x21e1cde6U,
    0xc33707d6U, 0xf4d50d87U, 0x455a14edU, 0xa9e3e905U, 0xfcefa3f8U,
    0x676f02d9U, 0x8d2a4c8aU, 0xfffa3942U, 0x8771f681U, 0x6d9d6122U,
    0xfde5380cU, 0xa4beea44U, 0x4bdecfa9U, 0xf6bb4b60U, 0xbebfbc70U,
    0x289b7ec6U, 0xeaa127faU, 0xd4ef3085U, 0x04881d05U, 0xd9d4d039U,
    0xe6db99e5U, 0x1fa27cf8U, 0xc4ac5665U, 0xf4292244U, 0x432aff97U,
    0xab9423a7U, 0xfc93a039U, 0x655b59c3U, 0x8f0ccc92U, 0xffeff47dU,
    0x85845dd1U, 0x6fa87e4fU, 0xfe2ce6e0U, 0xa3014314U, 0x4e0811a1U,
    0xf7537e82U, 0xbd3af235U, 0x2ad7d2bbU, 0xeb86d391U,
};

inline constexpr std::array<std::uint32_t, 64> sha256_table{
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU,
    0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U, 0xd807aa98U, 0x12835b01U,
    0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U,
    0xc19bf174U, 0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU,
    0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU, 0x983e5152U,
    0xa831c66dU, 0xb00327c8U, 0xbf597fc7U, 0xc6e00bf3U, 0xd5a79147U,
    0x06ca6351U, 0x14292967U, 0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU,
    0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
    0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U, 0xd192e819U,
    0xd6990624U, 0xf40e3585U, 0x106aa070U, 0x19a4c116U, 0x1e376c08U,
    0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU,
    0x682e6ff3U, 0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U,
    0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U};

[[nodiscard]] constexpr auto rotl(std::uint32_t value,
                                  std::uint32_t bits) noexcept
    -> std::uint32_t {
    return (value << bits) | (value >> (32U - bits));
}

[[nodiscard]] constexpr auto rotr(std::uint32_t value, unsigned shift) noexcept
    -> std::uint32_t {
    return (value >> shift) | (value << (32U - shift));
}

[[nodiscard]] inline auto load_le32(const std::byte *p) noexcept
    -> std::uint32_t {
    return static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(p[0])) |
           (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(p[1]))
            << 8U) |
           (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(p[2]))
            << 16U) |
           (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(p[3]))
            << 24U);
}

inline void md5_block(const std::byte *block,
                      std::array<std::uint32_t, 4> &state) noexcept {
    std::array<std::uint32_t, 16> words{};
    for (std::size_t i = 0; i < words.size(); ++i) {
        words[i] = load_le32(block + (i * 4));
    }

    std::uint32_t a = state[0];
    std::uint32_t b = state[1];
    std::uint32_t c = state[2];
    std::uint32_t d = state[3];

    for (std::uint32_t i = 0; i < 64; ++i) {
        std::uint32_t f = 0;
        std::uint32_t g = 0;
        if (i < 16) {
            f = (b & c) | (~b & d);
            g = i;
        } else if (i < 32) {
            f = (d & b) | (~d & c);
            g = ((5U * i) + 1U) % 16U;
        } else if (i < 48) {
            f = b ^ c ^ d;
            g = ((3U * i) + 5U) % 16U;
        } else {
            f = c ^ (b | ~d);
            g = (7U * i) % 16U;
        }

        f += a + md5_table[i] + words[g];
        a = d;
        d = c;
        c = b;
        b += rotl(f, md5_shift[i]);
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
}

inline void sha256_block(const std::byte *block,
                         std::array<std::uint32_t, 8> &hash) noexcept {
    std::array<std::uint32_t, 64> schedule{};
    for (std::size_t i = 0; i < 16U; ++i) {
        schedule[i] = (static_cast<std::uint32_t>(
                           std::to_integer<std::uint8_t>(block[i * 4U]))
                       << 24U) |
                      (static_cast<std::uint32_t>(
                           std::to_integer<std::uint8_t>(block[i * 4U + 1U]))
                       << 16U) |
                      (static_cast<std::uint32_t>(
                           std::to_integer<std::uint8_t>(block[i * 4U + 2U]))
                       << 8U) |
                      static_cast<std::uint32_t>(
                          std::to_integer<std::uint8_t>(block[i * 4U + 3U]));
    }
    for (std::size_t i = 16U; i < 64U; ++i) {
        const auto s0 = rotr(schedule[i - 15U], 7U) ^
                        rotr(schedule[i - 15U], 18U) ^
                        (schedule[i - 15U] >> 3U);
        const auto s1 = rotr(schedule[i - 2U], 17U) ^
                        rotr(schedule[i - 2U], 19U) ^ (schedule[i - 2U] >> 10U);
        schedule[i] = schedule[i - 16U] + s0 + schedule[i - 7U] + s1;
    }

    auto a = hash[0];
    auto b = hash[1];
    auto c = hash[2];
    auto d = hash[3];
    auto e = hash[4];
    auto f = hash[5];
    auto g = hash[6];
    auto h = hash[7];
    for (std::size_t i = 0; i < 64U; ++i) {
        const auto s1 = rotr(e, 6U) ^ rotr(e, 11U) ^ rotr(e, 25U);
        const auto choice = (e & f) ^ (~e & g);
        const auto temp1 = h + s1 + choice + sha256_table[i] + schedule[i];
        const auto s0 = rotr(a, 2U) ^ rotr(a, 13U) ^ rotr(a, 22U);
        const auto majority = (a & b) ^ (a & c) ^ (b & c);
        const auto temp2 = s0 + majority;
        h = g;
        g = f;
        f = e;
        e = d + temp1;
        d = c;
        c = b;
        b = a;
        a = temp1 + temp2;
    }
    hash[0] += a;
    hash[1] += b;
    hash[2] += c;
    hash[3] += d;
    hash[4] += e;
    hash[5] += f;
    hash[6] += g;
    hash[7] += h;
}

} // namespace detail

/// Compatibility-only raw 16-byte MD5 digest of `data` in RFC 1321 byte order.
///
/// Reproduces reference derivations for world generation and offline player
/// UUIDs. Never use this digest for authentication, integrity or secret
/// storage; new security features use OpenSSL EVP, BLAKE3 or libsodium.
[[nodiscard]] inline auto md5(std::span<const std::byte> data) noexcept
    -> std::array<std::byte, 16> {
    std::array<std::uint32_t, 4> state{0x67452301U, 0xefcdab89U, 0x98badcfeU,
                                       0x10325476U};

    const std::size_t full_blocks = data.size() / 64;
    for (std::size_t i = 0; i < full_blocks; ++i) {
        detail::md5_block(data.data() + (i * 64), state);
    }

    std::array<std::byte, 128> tail{};
    const std::size_t remainder = data.size() - (full_blocks * 64);
    if (remainder != 0) {
        std::memcpy(tail.data(), data.data() + (full_blocks * 64), remainder);
    }
    tail[remainder] = std::byte{0x80};

    const std::size_t tail_length = remainder < 56 ? 64 : 128;
    const std::uint64_t bit_length =
        static_cast<std::uint64_t>(data.size()) * 8U;
    for (std::size_t i = 0; i < 8; ++i) {
        tail[tail_length - 8 + i] =
            static_cast<std::byte>((bit_length >> (8U * i)) & 0xFFU);
    }

    for (std::size_t offset = 0; offset < tail_length; offset += 64) {
        detail::md5_block(tail.data() + offset, state);
    }

    std::array<std::byte, 16> digest{};
    for (std::size_t i = 0; i < 4; ++i) {
        digest[i * 4] = static_cast<std::byte>(state[i] & 0xFFU);
        digest[i * 4 + 1] = static_cast<std::byte>((state[i] >> 8U) & 0xFFU);
        digest[i * 4 + 2] = static_cast<std::byte>((state[i] >> 16U) & 0xFFU);
        digest[i * 4 + 3] = static_cast<std::byte>((state[i] >> 24U) & 0xFFU);
    }
    return digest;
}

/// Compatibility-only MD5 overload for text. The bytes are hashed verbatim;
/// callers pass UTF-8 encoded strings. See the span overload for the security
/// boundary.
[[nodiscard]] inline auto md5(std::string_view text) noexcept
    -> std::array<std::byte, 16> {
    return md5(std::as_bytes(std::span<const char>{text.data(), text.size()}));
}

/// Compatibility-only raw 32-byte SHA-256 digest of `data` in FIPS 180-4 byte
/// order.
///
/// Reproduces the Java-compatible biome seed obfuscation derivation. Never use
/// this digest as an integrity or authentication primitive; new security
/// features use OpenSSL EVP, BLAKE3 or libsodium.
[[nodiscard]] inline auto sha256(std::span<const std::byte> data) noexcept
    -> std::array<std::byte, 32> {
    std::array<std::uint32_t, 8> hash{0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U,
                                      0xa54ff53aU, 0x510e527fU, 0x9b05688cU,
                                      0x1f83d9abU, 0x5be0cd19U};

    const std::size_t full_blocks = data.size() / 64;
    for (std::size_t i = 0; i < full_blocks; ++i) {
        detail::sha256_block(data.data() + (i * 64), hash);
    }

    std::array<std::byte, 128> tail{};
    const std::size_t remainder = data.size() - (full_blocks * 64);
    if (remainder != 0) {
        std::memcpy(tail.data(), data.data() + (full_blocks * 64), remainder);
    }
    tail[remainder] = std::byte{0x80};

    const std::size_t tail_length = remainder < 56 ? 64 : 128;
    const std::uint64_t bit_length =
        static_cast<std::uint64_t>(data.size()) * 8U;
    for (std::size_t i = 0; i < 8; ++i) {
        tail[tail_length - 8 + i] =
            static_cast<std::byte>((bit_length >> (56U - (8U * i))) & 0xFFU);
    }

    for (std::size_t offset = 0; offset < tail_length; offset += 64) {
        detail::sha256_block(tail.data() + offset, hash);
    }

    std::array<std::byte, 32> digest{};
    for (std::size_t i = 0; i < hash.size(); ++i) {
        digest[i * 4U] = static_cast<std::byte>(hash[i] >> 24U);
        digest[i * 4U + 1U] = static_cast<std::byte>(hash[i] >> 16U);
        digest[i * 4U + 2U] = static_cast<std::byte>(hash[i] >> 8U);
        digest[i * 4U + 3U] = static_cast<std::byte>(hash[i]);
    }
    return digest;
}

/// Compatibility-only SHA-256 overload for text. The bytes are hashed verbatim.
/// See the span overload for the security boundary.
[[nodiscard]] inline auto sha256(std::string_view text) noexcept
    -> std::array<std::byte, 32> {
    return sha256(
        std::as_bytes(std::span<const char>{text.data(), text.size()}));
}

} // namespace refrain::core::hash
