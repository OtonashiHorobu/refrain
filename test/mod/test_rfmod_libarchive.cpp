// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/data/checksum.hpp>
#include <refrain/mod/rfmod.hpp>

#include <boost/ut.hpp>

#include <zstd.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace boost::ut;

namespace mod = refrain::mod;

[[nodiscard]] auto bytes_of(std::string_view text) -> std::vector<std::byte> {
    std::vector<std::byte> out(text.size());
    if (!text.empty()) {
        std::memcpy(out.data(), text.data(), text.size());
    }
    return out;
}

[[nodiscard]] auto decompress(std::span<const std::byte> archive)
    -> std::vector<std::byte> {
    const auto size{ZSTD_getFrameContentSize(archive.data(), archive.size())};
    expect(size != ZSTD_CONTENTSIZE_ERROR && size != ZSTD_CONTENTSIZE_UNKNOWN);
    if (size == ZSTD_CONTENTSIZE_ERROR || size == ZSTD_CONTENTSIZE_UNKNOWN) {
        return {};
    }
    std::vector<std::byte> tar(static_cast<std::size_t>(size));
    const auto written{ZSTD_decompress(tar.data(), tar.size(), archive.data(),
                                       archive.size())};
    expect(ZSTD_isError(written) == 0 && written == size);
    if (ZSTD_isError(written) != 0 || written != size) {
        return {};
    }
    return tar;
}

struct inputs_owner {
    std::vector<std::pair<std::string, std::vector<std::byte>>> files{};

    auto add(std::string path, std::vector<std::byte> data) -> inputs_owner & {
        files.emplace_back(std::move(path), std::move(data));
        return *this;
    }

    [[nodiscard]] auto view() const -> std::vector<mod::rfmod_input> {
        std::vector<mod::rfmod_input> out;
        out.reserve(files.size());
        for (const auto &[path, data] : files) {
            out.push_back(mod::rfmod_input{
                .path = path,
                .data = std::span<const std::byte>{data.data(), data.size()}});
        }
        return out;
    }
};

suite rfmod_libarchive_tests = [] {
    "rfmod/writer emits the frozen byte-for-byte ustar layout"_test = [] {
        inputs_owner inputs;
        inputs.add("assets/\u00df/\u00fc.txt", {})
            .add("data/" + std::string(120, 'a') + "/nested.json",
                 bytes_of("long"))
            .add("manifest.toml",
                 bytes_of("[mod]\nid = \"refrain.test.rfmod\"\n"))
            .add("scripts/main.lua", std::vector<std::byte>(700, std::byte{7}));
        const auto source{inputs.view()};
        auto archive{mod::build_rfmod(source)};
        expect(static_cast<bool>(archive));
        if (!archive) {
            return;
        }
        const auto tar{decompress(*archive)};
        expect(tar.size() == 5120U);
        if (tar.size() != 5120U) {
            return;
        }
        expect(
            refrain::data::to_hex(refrain::data::blake3(tar)) ==
            "69cc8d83626b49531f395d22e9881c8a637b05e14390d305eb9d4210a49eacf8");

        // NUL-terminated octal fields and zero device numbers are part of the
        // frozen format; libarchive emits space-terminated octal by default.
        expect(
            std::string_view{reinterpret_cast<const char *>(tar.data()) + 100,
                             8} == std::string_view{"0000644\0", 8});
        for (const std::size_t offset : {108U, 116U}) {
            expect(std::string_view{reinterpret_cast<const char *>(tar.data()) +
                                        offset,
                                    8} == std::string_view{"0000000\0", 8});
        }
        expect(
            std::string_view{reinterpret_cast<const char *>(tar.data()) + 136,
                             12} == std::string_view{"00000000000\0", 12});
        expect(
            std::string_view{reinterpret_cast<const char *>(tar.data()) + 124,
                             12} == std::string_view{"00000000000\0", 12});
        expect(std::memcmp(tar.data() + 257, "ustar\0", 6) == 0);
        expect(std::memcmp(tar.data() + 263, "00", 2) == 0);
        for (std::size_t index{329}; index < 345; ++index) {
            expect(tar[index] == std::byte{0});
        }
        expect(std::all_of(tar.end() - 1024, tar.end(), [](std::byte value) {
            return value == std::byte{0};
        }));
    };

    "rfmod/writer rejects paths that cannot fit ustar fields"_test = [] {
        inputs_owner too_long_prefix;
        too_long_prefix.add(std::string(156, 'a') + "/x.json", bytes_of("x"));
        expect(!mod::build_rfmod(too_long_prefix.view()));

        inputs_owner too_long_total;
        too_long_total.add(std::string(300, 'a') + "/x.json", bytes_of("x"));
        expect(!mod::build_rfmod(too_long_total.view()));
    };

    "rfmod/writer aborts cleanly when a later member exceeds ustar fields"_test =
        [] {
            // A valid entry is written before the overlong path fails, so the
            // libarchive writer is in data state when the error return runs.
            inputs_owner inputs;
            inputs.add("assets/a.json", bytes_of("ok"))
                .add("data/" + std::string(156, 'a') + "/x.json",
                     bytes_of("x"));
            const auto result{mod::build_rfmod(inputs.view())};
            expect(!result);
            if (result) {
                return;
            }
            expect(result.error().code ==
                   refrain::error_code::invalid_argument);
        };

    "rfmod/writer roundtrips unicode and long-prefix paths"_test = [] {
        inputs_owner inputs;
        inputs.add("data/refrain_test/lang/espa\u00b1ol.json", bytes_of("u"))
            .add("data/" + std::string(120, 'a') + "/nested.json",
                 bytes_of("long"));
        const auto source{inputs.view()};
        auto archive{mod::build_rfmod(source)};
        expect(static_cast<bool>(archive));
        if (!archive) {
            return;
        }
        auto reader{mod::rfmod_reader::open(*archive)};
        expect(static_cast<bool>(reader));
        if (!reader) {
            return;
        }
        expect(reader->file_count() == 2U);
        expect(reader->find("data/refrain_test/lang/espa\u00b1ol.json") !=
               nullptr);
        expect(reader->find("data/" + std::string(120, 'a') + "/nested.json") !=
               nullptr);
    };
};

} // namespace
