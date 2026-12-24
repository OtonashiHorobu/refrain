// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/core/utf8.hpp>
#include <refrain/data/path.hpp>
#include <refrain/net/base.hpp>
#include <refrain/net/primitives.hpp>

#include <boost/ut.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace {

using namespace boost::ut;
namespace net = refrain::net;

[[nodiscard]] auto encode_sample(net::writer &out, const std::int32_t &value)
    -> refrain::status {
    out.write_i32(value);
    return refrain::status_ok();
}

[[nodiscard]] auto encode_failure(net::writer &, const std::int32_t &)
    -> refrain::status {
    return std::unexpected{refrain::make_error(refrain::error_code::parse_error,
                                               "codec rejected value")};
}

/// Wire formula used by the former chunk packet helper, kept as an equivalence
/// oracle for the coordinates that helper received.
[[nodiscard]] auto legacy_pack_block_position(std::int32_t x, std::int32_t y,
                                              std::int32_t z) -> std::int64_t {
    return (static_cast<std::int64_t>(x & 0x3FFFFFF) << 38) |
           (static_cast<std::int64_t>(z & 0x3FFFFFF) << 12) |
           static_cast<std::int64_t>(y & 0xFFF);
}

const suite util_helper_tests = [] {
    "encode_packet prefixes the VarInt id and propagates codec errors"_test =
        [] {
            const auto encoded{net::encode_packet(
                0x1234U, std::int32_t{-123456}, encode_sample)};
            expect(encoded.has_value());
            if (!encoded) {
                return;
            }
            net::reader reader{*encoded};
            const auto id{reader.read_varint()};
            const auto payload{reader.read_i32()};
            expect(id.has_value() && *id == 0x1234U);
            expect(payload.has_value() && *payload == -123456);
            expect(reader.empty());

            const auto failed{
                net::encode_packet(1U, std::int32_t{0}, encode_failure)};
            expect(!failed.has_value());
            if (!failed) {
                expect(failed.error().code == refrain::error_code::parse_error);
                expect(failed.error().message == "codec rejected value");
            }
        };

    "random_uuid produces distinct version 4 identifiers"_test = [] {
        std::vector<net::uuid> ids;
        ids.reserve(64);
        for (int index{0}; index < 64; ++index) {
            const auto generated{net::random_uuid()};
            expect(generated.has_value());
            if (!generated) {
                return;
            }
            expect((generated->bytes[6] & 0xF0U) == 0x40U);
            expect((generated->bytes[8] & 0xC0U) == 0x80U);
            expect(net::uuid::parse(generated->to_string()).has_value());
            ids.push_back(*generated);
        }
        for (std::size_t i{0}; i < ids.size(); ++i) {
            for (std::size_t j{i + 1}; j < ids.size(); ++j) {
                expect(ids[i] != ids[j]);
            }
        }
    };

    "pack_block_position agrees with the chunk packet formula"_test = [] {
        const std::int32_t xs[]{0,   1,          -1,          16,
                                -16, 33'554'431, -33'554'432, -30'000'000};
        const std::int32_t ys[]{0, 64, -64, 2047, -2048};
        const std::int32_t zs[]{0, 3, -3, 12'345'678, -33'554'432};
        for (const auto x : xs) {
            for (const auto y : ys) {
                for (const auto z : zs) {
                    expect(net::pack_block_position(x, y, z) ==
                           legacy_pack_block_position(x, y, z));
                }
            }
        }
    };

    "net is_valid_utf8 matches the core predicate"_test = [] {
        const std::string_view samples[]{
            "",         "refrain",      "\xC2\x80",         "\xF4\x8F\xBF\xBF",
            "\xC0\x80", "\xED\xA0\x80", "\xF4\x90\x80\x80", "\xC2",
            "\x80",
        };
        for (const auto sample : samples) {
            expect(net::is_valid_utf8(sample) ==
                   refrain::core::is_valid_utf8(sample));
            expect(refrain::data::is_valid_utf8(sample) ==
                   refrain::core::is_valid_utf8(sample));
        }
    };
};

} // namespace
