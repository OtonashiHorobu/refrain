// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/core/event.hpp>
#include <refrain/core/hash.hpp>
#include <refrain/net/crypto.hpp>
#include <refrain/worldgen/biome/biome_manager.hpp>

#include <boost/ut.hpp>
#include <openssl/err.h>
#include <openssl/evp.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace {

namespace hash = refrain::core::hash;

[[nodiscard]] auto hex_of(std::span<const std::byte> bytes) -> std::string {
    constexpr char digits[]{"0123456789abcdef"};
    std::string out;
    out.reserve(bytes.size() * 2U);
    for (const std::byte byte : bytes) {
        const auto value = std::to_integer<unsigned int>(byte);
        out.push_back(digits[value >> 4U]);
        out.push_back(digits[value & 0x0FU]);
    }
    return out;
}

[[nodiscard]] auto bytes_of(std::string_view text)
    -> std::span<const std::byte> {
    return std::as_bytes(std::span<const char>{text.data(), text.size()});
}

[[nodiscard]] auto binary_range_bytes() -> std::string {
    std::string bytes;
    bytes.reserve(256U);
    for (unsigned int value{0}; value < 256U; ++value) {
        bytes.push_back(static_cast<char>(value));
    }
    return bytes;
}

// Compute a digest with OpenSSL EVP. A zero chunk_bytes performs one update;
// otherwise the input is fed in chunks of that size to exercise incremental
// hashing as well as one-shot hashing.
template <std::size_t size>
[[nodiscard]] auto evp_digest(const EVP_MD *algorithm,
                              std::span<const std::byte> data,
                              std::size_t chunk_bytes = 0U)
    -> std::optional<std::array<std::byte, size>> {
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> context{
        EVP_MD_CTX_new(), &EVP_MD_CTX_free};
    if (!context || EVP_DigestInit_ex(context.get(), algorithm, nullptr) <= 0) {
        ERR_clear_error();
        return std::nullopt;
    }
    auto update = [&](std::span<const std::byte> chunk) {
        return chunk.empty() ||
               EVP_DigestUpdate(context.get(), chunk.data(), chunk.size()) > 0;
    };
    if (chunk_bytes == 0U) {
        if (!update(data)) {
            ERR_clear_error();
            return std::nullopt;
        }
    } else {
        for (std::size_t offset{0}; offset < data.size();
             offset += chunk_bytes) {
            if (!update(data.subspan(
                    offset, std::min(chunk_bytes, data.size() - offset)))) {
                ERR_clear_error();
                return std::nullopt;
            }
        }
    }
    std::array<std::byte, size> digest{};
    unsigned int length{0};
    if (EVP_DigestFinal_ex(context.get(),
                           reinterpret_cast<unsigned char *>(digest.data()),
                           &length) <= 0 ||
        length != size) {
        ERR_clear_error();
        return std::nullopt;
    }
    return digest;
}

struct digest_case {
    std::string input;
    std::string_view md5_hex;
    std::string_view sha256_hex;
};

// The first eight inputs are RFC 1321 / FIPS 180-4 known-answer vectors; the
// remaining inputs pin padding and block boundaries, UTF-8 and binary bytes.
const std::array<digest_case, 22> known_digests{{
    {"", "d41d8cd98f00b204e9800998ecf8427e",
     "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
    {"a", "0cc175b9c0f1b6a831c399e269772661",
     "ca978112ca1bbdcafac231b39a23dc4da786eff8147c4e72b9807785afee48bb"},
    {"abc", "900150983cd24fb0d6963f7d28e17f72",
     "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
    {"message digest", "f96b697d7cb7938d525a2f31aaf161d0",
     "f7846f55cf23e14eebeab5b4e1550cad5b509e3348fbc4efa3a1413d393cb650"},
    {"abcdefghijklmnopqrstuvwxyz", "c3fcd3d76192e4007dfb496cca67e13b",
     "71c480df93d6ae2f1efad1447c66c9525e316218cf51fc8d9ed832f2daf18b73"},
    {"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789",
     "d174ab98d277d9f5a5611c2c9f419d9f",
     "db4bfcbd4da0cd85a60c3c37d3fbd8805c77f15fc6b1fdfe614ee0a7c8fdb4c0"},
    {"1234567890"
     "1234567890"
     "1234567890"
     "1234567890"
     "1234567890"
     "1234567890"
     "1234567890"
     "1234567890",
     "57edf4a22be3c955ac49da2e2107b67a",
     "f371bc4a311f2b009eef952dd83ca80e2b60026c8e935592d0f9c308453c813e"},
    {"The quick brown fox jumps over the lazy dog",
     "9e107d9d372bb6826bd81d3542a419d6",
     "d7a8fbb307d7809469ca9abcb0082e4f8d5651e46d3cdb762d02d0bf37c9e592"},
    {std::string(55, 'A'), "e38a93ffe074a99b3fed47dfbe37db21",
     "8963cc0afd622cc7574ac2011f93a3059b3d65548a77542a1559e3d202e6ab00"},
    {std::string(56, 'A'), "a2f3e2024931bd470555002aa5ccc010",
     "6ea719cefa4b31862035a7fa606b7cc3602f46231117d135cc7119b3c1412314"},
    {std::string(63, 'A'), "5f1c4bb2970471a5c75b7ba1dc9ee3ed",
     "1b58d00f5b1fbd2a1884d666a2be33c2fa7463dff32cd60ef200c0f750a6b70f"},
    {std::string(64, 'A'), "d289a97565bc2d27ac8b8545a5ddba45",
     "d53eda7a637c99cc7fb566d96e9fa109bf15c478410a3f5eb4d4c4e26cd081f6"},
    {std::string(65, 'A'), "162b6d6eb17cd9da55f95f8c73a32dda",
     "836203944f4c0280461ad73d31457c22ba19d1d99e232dc231000085899e00a2"},
    {std::string(119, 'A'), "4f428c9ec478ab46260c143f95b68bd6",
     "17d2f0f7197a6612e311d141781f2b9539c4aef7affd729246c401890e000dde"},
    {std::string(120, 'A'), "2fc9840470860d0d8e67a2207d15c4c9",
     "a4f4256159ea6fb23b27eb8c5eb9cfb9083475985f355a85c78de8f2fef2b3ac"},
    {std::string(127, 'A'), "8bd9d049efff74b0a4a4fcb2eb563702",
     "026134f6117e45a37c5c2dc2f330bdd274c6dc087526b91ecec4d6dac9bb7346"},
    {std::string(128, 'A'), "af35b0d348e5162036e183339d385b0c",
     "b6ac3cc10386331c765f04f041c147d0f278f2aed8eaa021e2d0057fc6f6ff9e"},
    {std::string(129, 'A'), "73c804ed1d6216da1c49ea4cded846cc",
     "e7118c3a89bf814ded2ab232303565239253f59fdea93e27d0206e175492e3a7"},
    {std::string(1000, 'A'), "7644672d049290f0390d9c993c7d343d",
     "c2e686823489ced2017f6059b8b239318b6364f6dcd835d0a519105a1eadd6e4"},
    {"caf\xc3\xa9 \xe2\x98\x83 \xf0\x9f\x9a\x80",
     "d0398d7f95654e4525b44d33b33c4234",
     "89ac730d681f4511f69e08b3191795cce8198e1820a29cd3cbc011e7efc65b2c"},
    {binary_range_bytes(), "e2c865db4162bed963bfaa9ef6ac18f0",
     "40aff2e9d2d8922e47afd4648e6967497158785fbd1da870e7110266bf944880"},
    {std::string{"\x00\x00\x01\x00\xff\x80", 6},
     "09a04b5e2e0d1171d7015183ba4d19ba",
     "eb5bde2af123e32d64f1f5c87d23b275bb3fe8637274426e39414b52f6b46c05"},
}};

} // namespace

using namespace boost::ut;

suite<"core/hash"> hash_tests = [] {
    "non-cryptographic fnv1a_64 matches the canonical 64-bit known answers"_test =
        [] {
            expect(hash::fnv_offset_basis == 14695981039346656037ULL);
            expect(hash::fnv_prime == 1099511628211ULL);
            expect(hash::fnv1a_64(std::string_view{}) == 0xcbf29ce484222325ULL);
            expect(hash::fnv1a_64(std::string_view{"a"}) ==
                   0xaf63dc4c8601ec8cULL);
            expect(hash::fnv1a_64(std::string_view{"foobar"}) ==
                   0x85944171f73967e8ULL);
        };

    "fnv1a_64 state continuation matches a single hash"_test = [] {
        const std::string_view first{"minecraft:"};
        const std::string_view second{"stone"};
        expect(hash::fnv1a_64(second, hash::fnv1a_64(first)) ==
               hash::fnv1a_64(std::string{"minecraft:stone"}));
        const auto bytes =
            std::as_bytes(std::span<const char>{first.data(), first.size()});
        expect(hash::fnv1a_64(bytes) == hash::fnv1a_64(first));
        expect(hash::fnv1a_64_le(0x0102030405060708ULL) ==
               hash::fnv1a_64(
                   std::string_view{"\x08\x07\x06\x05\x04\x03\x02\x01", 8}));
        const std::string le42{"\x2a", 1};
        expect(
            hash::fnv1a_64_le(42U, hash::fnv1a_64(first)) ==
            hash::fnv1a_64(le42 + std::string(7, '\0'), hash::fnv1a_64(first)));
    };

    "compatibility md5 matches the pinned known answers"_test = [] {
        for (const auto &entry : known_digests) {
            expect(hex_of(hash::md5(entry.input)) == entry.md5_hex);
        }
    };

    "compatibility sha256 matches the pinned known answers"_test = [] {
        for (const auto &entry : known_digests) {
            expect(hex_of(hash::sha256(entry.input)) == entry.sha256_hex);
        }
    };

    "OpenSSL EVP MD5 pins the known answers and matches compatibility md5"_test =
        [] {
            for (const auto &entry : known_digests) {
                const auto evp =
                    evp_digest<16U>(EVP_md5(), bytes_of(entry.input));
                expect(evp.has_value());
                if (!evp) {
                    continue;
                }
                expect(hex_of(*evp) == entry.md5_hex);
                expect(hash::md5(entry.input) == *evp);
            }
        };

    "OpenSSL EVP SHA-256 pins the known answers and matches compatibility "
    "sha256"_test = [] {
        for (const auto &entry : known_digests) {
            const auto evp =
                evp_digest<32U>(EVP_sha256(), bytes_of(entry.input));
            expect(evp.has_value());
            if (!evp) {
                continue;
            }
            expect(hex_of(*evp) == entry.sha256_hex);
            expect(hash::sha256(entry.input) == *evp);
        }
    };

    "chunked OpenSSL EVP updates match compatibility md5 and sha256"_test = [] {
        for (const std::size_t chunk_bytes : {1U, 7U, 63U, 64U, 65U}) {
            for (const auto &entry : known_digests) {
                const auto bytes = bytes_of(entry.input);
                const auto md5 = evp_digest<16U>(EVP_md5(), bytes, chunk_bytes);
                const auto sha256 =
                    evp_digest<32U>(EVP_sha256(), bytes, chunk_bytes);
                expect(md5.has_value());
                expect(sha256.has_value());
                if (md5 && sha256) {
                    expect(hash::md5(entry.input) == *md5);
                    expect(hash::sha256(entry.input) == *sha256);
                }
            }
        }
    };

    // This helper delegates to the compatibility-only core derivation; it is
    // not a separate OpenSSL implementation. EVP parity is pinned above.
    "net::md5 delegates to the compatibility-only core derivation for offline "
    "UUIDs"_test = [] {
        for (const auto &entry : known_digests) {
            const auto shared = hash::md5(entry.input);
            const auto via_net = refrain::net::md5(entry.input);
            expect(via_net.has_value());
            if (via_net) {
                expect(*via_net == shared);
            }
        }
    };

    "shared sha256 preserves the biome seed obfuscation derivation"_test = [] {
        constexpr std::array<std::int64_t, 5> seeds{0, 1, 12345, -1, 987654321};
        for (const std::int64_t seed : seeds) {
            std::array<std::byte, 8> bytes{};
            for (std::size_t i{0}; i < bytes.size(); ++i) {
                bytes[i] = static_cast<std::byte>(
                    (static_cast<std::uint64_t>(seed) >> (i * 8U)) & 0xFFU);
            }
            const auto digest = hash::sha256(std::span<const std::byte>{bytes});
            std::uint64_t value{0};
            for (std::size_t i{0}; i < 8U; ++i) {
                value |= static_cast<std::uint64_t>(
                             std::to_integer<std::uint8_t>(digest[i]))
                         << (i * 8U);
            }
            expect(refrain::worldgen::biome_manager::obfuscate_seed(
                       static_cast<refrain::worldgen::jlong>(seed)) ==
                   static_cast<refrain::worldgen::jlong>(value));
        }
    };
};
