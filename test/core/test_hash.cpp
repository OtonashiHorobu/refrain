// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/core/event.hpp>
#include <refrain/core/hash.hpp>
#include <refrain/net/crypto.hpp>
#include <refrain/worldgen/biome/biome_manager.hpp>
#include <refrain/worldgen/core/md5.hpp>

#include <boost/ut.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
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

struct digest_case {
    std::string input;
    std::string_view md5_hex;
    std::string_view sha256_hex;
};

const std::array<digest_case, 10> known_digests{{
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
    {"The quick brown fox jumps over the lazy dog",
     "9e107d9d372bb6826bd81d3542a419d6",
     "d7a8fbb307d7809469ca9abcb0082e4f8d5651e46d3cdb762d02d0bf37c9e592"},
    {std::string(55, 'A'), "e38a93ffe074a99b3fed47dfbe37db21",
     "8963cc0afd622cc7574ac2011f93a3059b3d65548a77542a1559e3d202e6ab00"},
    {std::string(56, 'A'), "a2f3e2024931bd470555002aa5ccc010",
     "6ea719cefa4b31862035a7fa606b7cc3602f46231117d135cc7119b3c1412314"},
    {std::string(64, 'A'), "d289a97565bc2d27ac8b8545a5ddba45",
     "d53eda7a637c99cc7fb566d96e9fa109bf15c478410a3f5eb4d4c4e26cd081f6"},
    {std::string(128, 'A'), "af35b0d348e5162036e183339d385b0c",
     "b6ac3cc10386331c765f04f041c147d0f278f2aed8eaa021e2d0057fc6f6ff9e"},
}};

} // namespace

using namespace boost::ut;

suite<"core/hash"> hash_tests = [] {
    "fnv1a_64 matches the canonical 64-bit known answers"_test = [] {
        expect(hash::fnv_offset_basis == 14695981039346656037ULL);
        expect(hash::fnv_prime == 1099511628211ULL);
        expect(hash::fnv1a_64(std::string_view{}) == 0xcbf29ce484222325ULL);
        expect(hash::fnv1a_64(std::string_view{"a"}) == 0xaf63dc4c8601ec8cULL);
        expect(hash::fnv1a_64(std::string_view{"foobar"}) ==
               0x85944171f73967e8ULL);
    };

    "fnv1a_64 state continuation matches a single hash"_test = [] {
        const std::string_view first{"minecraft:"};
        const std::string_view second{"stone"};
        expect(hash::fnv1a_64(second, hash::fnv1a_64(first)) ==
               hash::fnv1a_64(std::string{"minecraft:stone"}));
        const auto bytes = std::as_bytes(
            std::span<const char>{first.data(), first.size()});
        expect(hash::fnv1a_64(bytes) == hash::fnv1a_64(first));
        expect(hash::fnv1a_64_le(0x0102030405060708ULL) ==
               hash::fnv1a_64(
                   std::string_view{"\x08\x07\x06\x05\x04\x03\x02\x01", 8}));
        const std::string le42{"\x2a", 1};
        expect(hash::fnv1a_64_le(42U, hash::fnv1a_64(first)) ==
               hash::fnv1a_64(le42 + std::string(7, '\0'),
                              hash::fnv1a_64(first)));
    };

    "md5 matches the RFC 1321 known answers"_test = [] {
        for (const auto &entry : known_digests) {
            expect(hex_of(hash::md5(entry.input)) == entry.md5_hex);
        }
    };

    "sha256 matches the FIPS 180-4 known answers"_test = [] {
        for (const auto &entry : known_digests) {
            expect(hex_of(hash::sha256(entry.input)) == entry.sha256_hex);
        }
    };

    "shared md5 has parity with the OpenSSL and worldgen implementations"_test =
        [] {
        for (const auto &entry : known_digests) {
            const auto shared = hash::md5(entry.input);
            const auto legacy = refrain::worldgen::md5(entry.input);
            for (std::size_t i{0}; i < shared.size(); ++i) {
                expect(std::to_integer<std::uint8_t>(shared[i]) == legacy[i]);
            }
            const auto openssl = refrain::net::md5(entry.input);
            expect(openssl.has_value());
            if (openssl) {
                expect(shared == *openssl);
            }
        }
    };

    "shared sha256 preserves the biome seed obfuscation derivation"_test = [] {
        constexpr std::array<std::int64_t, 5> seeds{0, 1, 12345, -1,
                                                    987654321};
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
