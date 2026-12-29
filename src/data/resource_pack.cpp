// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// Resource-pack composition: language-table validation/merge plus a
// byte-reproducible ZIP writer.
//
// Reproducibility rules, restated here because every branch below must obey
// them (a violation changes the SHA-1 and makes clients re-download a pack that
// did not change):
//  - entries are emitted in path-byte order, one central-directory record per
//    entry, no directory entries, no comments, no Zip64, no OS metadata;
//  - the timestamp is the DOS epoch 1980-01-01 00:00:00 (`{time, date} =
//    {0, 0x0021}`) and both version fields claim MS-DOS compatibility at
//    version 20, so no extra field is required anywhere;
//  - compression is deflate with pinned settings (`Z_BEST_SPEED`,
//    `Z_DEFAULT_STRATEGY`, raw deflate, window bits 15, mem level 8); an entry
//    is stored uncompressed when raw deflate did not shrink it, which is a
//    function of the entry bytes alone, and the chosen method, both sizes and
//    the CRC are written into the header, so the reader needs no host detail;
//  - the CRC and hash are computed here rather than through the vendor
//    bindings so the archive does not depend on a library's build options.
// `data/` trees are datapack content and are never copied into a resource pack.

#include <refrain/core/hash.hpp>
#include <refrain/data/json.hpp>
#include <refrain/data/path.hpp>
#include <refrain/data/resource_location.hpp>
#include <refrain/data/resource_pack.hpp>

#include <fmt/format.h>

#include <zlib.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace refrain::data {
namespace {

constexpr std::string_view assets_prefix{"assets/"};
constexpr std::string_view language_directory{"lang/"};
constexpr std::string_view json_suffix{".json"};

/// Only this many problems are kept per composition; `total()` reports how many
/// were skipped, so the report stays bounded on a table with thousands of
/// defects.
constexpr std::size_t max_reported{language_diagnostics::max_reported};

/// Render a key for an error message or diagnostic without letting an
/// untrusted table smuggle control bytes or an unbounded string into operator
/// output. The cap matches the message-key limit, so a valid key is unchanged
/// and an invalid one stays identifiable by its prefix.
[[nodiscard]] auto diagnostic_key(std::string_view key) -> std::string {
    const auto capped{key.substr(0, max_message_key_bytes)};
    std::string out{};
    out.reserve(capped.size());
    for (const char character : capped) {
        const auto byte{static_cast<unsigned char>(character)};
        out.push_back(byte < 0x20U || byte == 0x7FU ? '?' : character);
    }
    return out;
}

[[nodiscard]] auto fail(std::string_view subject) -> error {
    return make_error(error_code::invalid_argument,
                      fmt::format("resource pack: {}", subject));
}

[[nodiscard]] auto fail(std::string_view layer, std::string_view subject)
    -> error {
    return make_error(
        error_code::invalid_argument,
        fmt::format("resource pack: layer \"{}\": {}", layer, subject));
}

void put_u16(std::vector<std::byte> &out, std::uint16_t value) {
    out.push_back(static_cast<std::byte>(value & 0xFFU));
    out.push_back(static_cast<std::byte>((value >> 8U) & 0xFFU));
}

void put_u32(std::vector<std::byte> &out, std::uint32_t value) {
    for (std::size_t shift = 0; shift < 4U; ++shift) {
        out.push_back(static_cast<std::byte>((value >> (8U * shift)) & 0xFFU));
    }
}

/// CRC-32/ISO-HDLC, the polynomial ZIP mandates.
///
/// `data::checksum.hpp` ships CRC-32C (Castagnoli), which is a different
/// polynomial and would make the archive unreadable, and zlib's own `crc32()`
/// is deliberately not used: the value is written into the header, so the
/// archive identity must not depend on the vendored build.
[[nodiscard]] auto zip_crc32(std::span<const std::byte> data) noexcept
    -> std::uint32_t {
    constexpr auto table = [] {
        std::array<std::uint32_t, 256> entries{};
        for (std::uint32_t index = 0; index < 256U; ++index) {
            auto value{index};
            for (std::uint32_t bit = 0; bit < 8U; ++bit) {
                value = (value & 1U) != 0U ? 0xEDB88320U ^ (value >> 1U)
                                           : value >> 1U;
            }
            entries[index] = value;
        }
        return entries;
    }();
    std::uint32_t crc{0xFFFFFFFFU};
    for (const std::byte value : data) {
        const auto byte{std::to_integer<unsigned char>(value)};
        crc = table[(crc ^ byte) & 0xFFU] ^ (crc >> 8U);
    }
    return crc ^ 0xFFFFFFFFU;
}

/// SHA-1 as the resource-pack wire hash.
///
/// `net::crypto::sha1()` exists but sits in the layer that depends on this one,
/// and `core/hash.hpp` has no SHA-1, so the 40-hex-digit digest the client
/// echoes back is computed here over the exact delivered bytes. The digest is
/// an identity token for cache comparison, not an authentication tag.
[[nodiscard]] auto sha1_hex(std::span<const std::byte> data) -> std::string {
    std::array<std::uint32_t, 5> state{0x67452301U, 0xEFCDAB89U, 0x98BADCFEU,
                                       0x10325476U, 0xC3D2E1F0U};
    const std::uint64_t bit_length{static_cast<std::uint64_t>(data.size()) *
                                   8ULL};
    auto process = [&state](std::span<const std::byte, 64> block) {
        std::array<std::uint32_t, 80> words{};
        for (std::size_t index = 0; index < 16U; ++index) {
            const auto *at{block.data() + index * 4U};
            words[index] = (static_cast<std::uint32_t>(
                                std::to_integer<unsigned char>(at[0]))
                            << 24U) |
                           (static_cast<std::uint32_t>(
                                std::to_integer<unsigned char>(at[1]))
                            << 16U) |
                           (static_cast<std::uint32_t>(
                                std::to_integer<unsigned char>(at[2]))
                            << 8U) |
                           static_cast<std::uint32_t>(
                               std::to_integer<unsigned char>(at[3]));
        }
        for (std::size_t index = 16U; index < words.size(); ++index) {
            const auto value{words[index - 3U] ^ words[index - 8U] ^
                             words[index - 14U] ^ words[index - 16U]};
            words[index] = (value << 1U) | (value >> 31U);
        }
        auto [a, b, c, d, e] = state;
        for (std::size_t index = 0; index < words.size(); ++index) {
            std::uint32_t f{0};
            std::uint32_t constant{0};
            if (index < 20U) {
                f = (b & c) | (~b & d);
                constant = 0x5A827999U;
            } else if (index < 40U) {
                f = b ^ c ^ d;
                constant = 0x6ED9EBA1U;
            } else if (index < 60U) {
                f = (b & c) | (b & d) | (c & d);
                constant = 0x8F1BBCDCU;
            } else {
                f = b ^ c ^ d;
                constant = 0xCA62C1D6U;
            }
            const auto temp{((a << 5U) | (a >> 27U)) + f + e + constant +
                            words[index]};
            e = d;
            d = c;
            c = (b << 30U) | (b >> 2U);
            b = a;
            a = temp;
        }
        state[0] += a;
        state[1] += b;
        state[2] += c;
        state[3] += d;
        state[4] += e;
    };
    std::size_t offset{0};
    for (; offset + 64U <= data.size(); offset += 64U) {
        process(std::span<const std::byte, 64>{
            data.data() + static_cast<std::ptrdiff_t>(offset), 64U});
    }
    std::array<std::byte, 128> tail{};
    const std::size_t remainder{data.size() - offset};
    std::copy_n(data.begin() + static_cast<std::ptrdiff_t>(offset), remainder,
                tail.begin());
    tail[remainder] = std::byte{0x80};
    const std::size_t padded{remainder < 56U ? 64U : 128U};
    for (std::size_t index = 0; index < 8U; ++index) {
        tail[padded - 8U + index] = static_cast<std::byte>(
            (bit_length >> (56U - 8U * index)) & 0xFFULL);
    }
    process(std::span<const std::byte, 64>{tail.data(), 64U});
    if (padded == 128U) {
        process(std::span<const std::byte, 64>{tail.data() + 64U, 64U});
    }
    static constexpr char digits[]{"0123456789abcdef"};
    std::string out{};
    out.reserve(40U);
    for (const std::uint32_t word : state) {
        for (std::size_t shift = 0; shift < 8U; ++shift) {
            const auto nibble{(word >> (28U - 4U * shift)) & 0xFU};
            out.push_back(digits[nibble]);
        }
    }
    return out;
}

[[nodiscard]] auto message_key_segment_valid(std::string_view segment) noexcept
    -> bool {
    if (segment.empty() || segment.size() > max_message_key_bytes) {
        return false;
    }
    for (const char character : segment) {
        const bool valid = (character >= 'a' && character <= 'z') ||
                           (character >= 'A' && character <= 'Z') ||
                           (character >= '0' && character <= '9') ||
                           character == '_' || character == '-';
        if (!valid) {
            return false;
        }
    }
    return true;
}

/// Split a dotted message key into segments. A trailing dot yields a final
/// empty segment, which the caller rejects, so "a." is invalid.
[[nodiscard]] auto dotted_segments(std::string_view key)
    -> std::vector<std::string_view> {
    std::vector<std::string_view> segments{};
    std::size_t start{0};
    while (true) {
        const auto dot{key.find('.', start)};
        if (dot == std::string_view::npos) {
            segments.push_back(key.substr(start));
            return segments;
        }
        segments.push_back(key.substr(start, dot - start));
        start = dot + 1U;
    }
}

/// Translated text must be well-formed UTF-8 and free of control characters
/// except tab and LF (vanilla tables embed newlines in multi-line messages).
/// CR, DEL and the other C0 bytes would let a table smuggle terminal escapes or
/// split log lines, and the client renderer has no use for them.
[[nodiscard]] auto message_text_valid(std::string_view text) -> bool {
    if (text.size() > max_message_text_bytes || !is_valid_utf8(text)) {
        return false;
    }
    for (const char character : text) {
        const auto byte{static_cast<unsigned char>(character)};
        if (byte < 0x20U && byte != 0x09U && byte != 0x0AU) {
            return false;
        }
        if (byte == 0x7FU) {
            return false;
        }
    }
    return true;
}

/// Read four hexadecimal digits at `at` into `value`, without advancing.
[[nodiscard]] auto read_hex4(std::string_view text, std::size_t at, int &value)
    -> bool {
    if (at + 4U > text.size()) {
        return false;
    }
    int accumulator{0};
    for (std::size_t index = 0; index < 4U; ++index) {
        const char digit{text[at + index]};
        int nibble{0};
        if (digit >= '0' && digit <= '9') {
            nibble = digit - '0';
        } else if (digit >= 'a' && digit <= 'f') {
            nibble = digit - 'a' + 10;
        } else if (digit >= 'A' && digit <= 'F') {
            nibble = digit - 'A' + 10;
        } else {
            return false;
        }
        accumulator = (accumulator << 4) | nibble;
    }
    value = accumulator;
    return true;
}

/// Scan a JSON string starting at the opening quote, decoding escapes, and
/// reject malformed escapes, unescaped control bytes and unpaired surrogates.
/// The decoded value lands in `out`, which makes two spellings of one key
/// (`a\u0042` and `aB`) compare equal, as JSON requires.
[[nodiscard]] auto scan_string(std::string_view text, std::size_t &at,
                               std::string &out) -> bool {
    out.clear();
    if (at >= text.size() || text[at] != '"') {
        return false;
    }
    ++at;
    while (at < text.size()) {
        const auto byte{static_cast<unsigned char>(text[at])};
        if (byte == '"') {
            ++at;
            return is_valid_utf8(out);
        }
        if (byte < 0x20U) {
            return false;
        }
        if (byte != '\\') {
            out.push_back(text[at]);
            ++at;
            continue;
        }
        ++at;
        if (at >= text.size()) {
            return false;
        }
        const char escape{text[at]};
        ++at;
        switch (escape) {
        case '"':
        case '\\':
        case '/':
            out.push_back(escape);
            break;
        case 'b':
            out.push_back('\b');
            break;
        case 'f':
            out.push_back('\f');
            break;
        case 'n':
            out.push_back('\n');
            break;
        case 'r':
            out.push_back('\r');
            break;
        case 't':
            out.push_back('\t');
            break;
        case 'u': {
            int unit{0};
            if (!read_hex4(text, at, unit)) {
                return false;
            }
            at += 4U;
            auto code_point{static_cast<std::uint32_t>(unit)};
            if (code_point >= 0xD800U && code_point <= 0xDBFFU) {
                if (at + 6U > text.size() || text[at] != '\\' ||
                    text[at + 1U] != 'u') {
                    return false;
                }
                int low{0};
                if (!read_hex4(text, at + 2U, low)) {
                    return false;
                }
                if (low < 0xDC00 || low > 0xDFFF) {
                    return false;
                }
                at += 6U;
                code_point = 0x10000U + ((code_point - 0xD800U) << 10U) +
                             (static_cast<std::uint32_t>(low) - 0xDC00U);
                out.push_back(static_cast<char>(0xF0U | (code_point >> 18U)));
                out.push_back(
                    static_cast<char>(0x80U | ((code_point >> 12U) & 0x3FU)));
                out.push_back(
                    static_cast<char>(0x80U | ((code_point >> 6U) & 0x3FU)));
                out.push_back(static_cast<char>(0x80U | (code_point & 0x3FU)));
                break;
            }
            if (code_point >= 0xDC00U && code_point <= 0xDFFFU) {
                return false;
            }
            if (code_point < 0x80U) {
                out.push_back(static_cast<char>(code_point));
            } else if (code_point < 0x800U) {
                out.push_back(static_cast<char>(0xC0U | (code_point >> 6U)));
                out.push_back(static_cast<char>(0x80U | (code_point & 0x3FU)));
            } else {
                out.push_back(static_cast<char>(0xE0U | (code_point >> 12U)));
                out.push_back(
                    static_cast<char>(0x80U | ((code_point >> 6U) & 0x3FU)));
                out.push_back(static_cast<char>(0x80U | (code_point & 0x3FU)));
            }
            break;
        }
        default:
            return false;
        }
    }
    return false;
}

[[nodiscard]] auto skip_ws(std::string_view text, std::size_t &at) -> bool {
    while (at < text.size()) {
        const char character{text[at]};
        if (character == ' ' || character == '\t' || character == '\n' ||
            character == '\r') {
            ++at;
            continue;
        }
        return true;
    }
    return false;
}

/// Structural pre-scan of one language document, over the raw bytes rather than
/// the parsed DOM: `json::value` collapses a repeated key to its last value, so
/// a table that spells one key twice would pass a DOM check while silently
/// losing a translation, and the delivered pack would not say what its author
/// wrote. The scan enforces object shape, string members, key syntax, the entry
/// cap, and uniqueness, and returns the decoded keys in document order.
///
/// A rejected key is recorded in `problems` and scanning continues, because an
/// author who fixed only the first bad key would otherwise learn about the next
/// one on each rebuild; the scan still fails, so nothing partial is merged.
[[nodiscard]] auto
scan_language_object(std::string_view text, std::vector<std::string> &keys,
                     std::string_view path, std::string_view layer,
                     language_diagnostics *problems) -> result<void> {
    std::size_t at{0};
    std::string scratch{};
    auto bad = [&text](std::size_t offset, std::string_view subject) {
        return std::unexpected{
            fail(fmt::format("{} at offset {}", subject,
                             offset < text.size() ? offset : text.size()))};
    };
    auto record = [&](const std::string &key, std::string_view problem) {
        if (problems != nullptr) {
            problems->add(language_diagnostic{
                .path = std::string{path},
                .layer = std::string{layer},
                .key = diagnostic_key(key),
                .problem = std::string{problem},
            });
        }
    };
    bool rejected_key{false};
    if (!skip_ws(text, at)) {
        return bad(at, "language table is empty");
    }
    if (text[at] != '{') {
        return bad(at, "language table is not a JSON object");
    }
    ++at;
    if (!skip_ws(text, at)) {
        return bad(at, "language table is truncated");
    }
    if (text[at] == '}') {
        return {};
    }
    std::unordered_set<std::string> seen{};
    while (true) {
        const auto key_offset{at};
        if (!skip_ws(text, at)) {
            return bad(at, "language table is truncated");
        }
        std::string key{};
        if (!scan_string(text, at, key)) {
            return bad(key_offset, "language table member is not a string key");
        }
        if (key.empty() || !is_valid_message_key(key)) {
            record(key, fmt::format("the invalid message key \"{}\"",
                                    diagnostic_key(key)));
            rejected_key = true;
            if (!skip_ws(text, at)) {
                return bad(at, "language table is truncated");
            }
            if (text[at] != ':') {
                return bad(at, fmt::format("language table member \"{}\" is "
                                           "not followed by a colon",
                                           diagnostic_key(key)));
            }
            ++at;
            if (!skip_ws(text, at)) {
                return bad(at, "language table is truncated");
            }
            if (!scan_string(text, at, scratch)) {
                return bad(at, fmt::format("language table member \"{}\" is "
                                           "not a string value",
                                           diagnostic_key(key)));
            }
            if (!skip_ws(text, at)) {
                return bad(at, "language table is truncated");
            }
            if (text[at] == ',') {
                ++at;
                continue;
            }
            if (text[at] == '}') {
                ++at;
                break;
            }
            return bad(at, "language table has unexpected content");
        }
        if (!skip_ws(text, at)) {
            return bad(at, "language table is truncated");
        }
        if (text[at] != ':') {
            return bad(at, fmt::format("language table member \"{}\" is not "
                                       "followed by a colon",
                                       diagnostic_key(key)));
        }
        ++at;
        if (!skip_ws(text, at)) {
            return bad(at, "language table is truncated");
        }
        const auto value_offset{at};
        if (!scan_string(text, at, scratch)) {
            return bad(value_offset,
                       fmt::format("language table member \"{}\" is not a "
                                   "string value",
                                   diagnostic_key(key)));
        }
        if (!seen.insert(key).second) {
            return bad(key_offset, fmt::format("language table repeats the "
                                               "message key \"{}\"",
                                               diagnostic_key(key)));
        }
        keys.push_back(std::move(key));
        if (keys.size() > max_language_entries) {
            return std::unexpected{
                fail(fmt::format("language table exceeds the {} entry limit",
                                 max_language_entries))};
        }
        if (!skip_ws(text, at)) {
            return bad(at, "language table is truncated");
        }
        if (text[at] == ',') {
            ++at;
            continue;
        }
        if (text[at] == '}') {
            ++at;
            break;
        }
        return bad(at, "language table has unexpected content");
    }
    if (skip_ws(text, at)) {
        return bad(at, "language table has trailing content");
    }
    if (rejected_key) {
        return std::unexpected{
            fail("language table contains an invalid message key")};
    }
    return {};
}

[[nodiscard]] auto bytes_of(std::string_view text) -> std::vector<std::byte> {
    std::vector<std::byte> out{};
    out.reserve(text.size());
    for (const char character : text) {
        out.push_back(
            static_cast<std::byte>(static_cast<unsigned char>(character)));
    }
    return out;
}

/// Raw deflate of one entry with the pinned settings. An empty result means
/// "store this entry", either because deflate did not shrink it or because the
/// stream could not be produced; the choice is recorded in the header, so both
/// are valid and reproducible outcomes.
[[nodiscard]] auto deflate_entry(std::span<const std::byte> data)
    -> std::vector<std::byte> {
    if (data.empty()) {
        return {};
    }
    std::size_t capacity{static_cast<std::size_t>(
        compressBound(static_cast<uLong>(data.size())))};
    for (std::size_t attempt = 0; attempt < 4U; ++attempt) {
        std::vector<std::byte> buffer(capacity);
        z_stream stream{};
        stream.next_in =
            const_cast<Bytef *>(reinterpret_cast<const Bytef *>(data.data()));
        stream.avail_in = static_cast<uInt>(data.size());
        stream.next_out = reinterpret_cast<Bytef *>(buffer.data());
        stream.avail_out = static_cast<uInt>(buffer.size());
        if (deflateInit2(&stream, Z_BEST_SPEED, Z_DEFLATED, -15, 8,
                         Z_DEFAULT_STRATEGY) != Z_OK) {
            return {};
        }
        const auto code{deflate(&stream, Z_FINISH)};
        const auto produced{stream.total_out};
        deflateEnd(&stream);
        if (code == Z_STREAM_END) {
            buffer.resize(static_cast<std::size_t>(produced));
            if (buffer.size() >= data.size()) {
                return {};
            }
            return buffer;
        }
        if (code != Z_BUF_ERROR && code != Z_OK) {
            return {};
        }
        capacity = capacity * 2U + 64U;
    }
    return {};
}

struct central_record {
    std::uint32_t crc{0};
    std::uint32_t compressed_size{0};
    std::uint32_t uncompressed_size{0};
    std::uint32_t local_offset{0};
    std::uint16_t method{0};
    std::string name{};
};

} // namespace

auto is_valid_message_key(std::string_view key) noexcept -> bool {
    if (key.empty() || key.size() > max_message_key_bytes) {
        return false;
    }
    const auto segments{dotted_segments(key)};
    if (segments.size() < 2U) {
        return false;
    }
    return std::ranges::all_of(segments, [](std::string_view segment) {
        return message_key_segment_valid(segment);
    });
}

auto is_valid_locale(std::string_view locale) noexcept -> bool {
    if (locale.empty() || locale.size() > 35U) {
        return false;
    }
    std::size_t segments{0};
    std::size_t start{0};
    for (std::size_t index = 0; index <= locale.size(); ++index) {
        if (index != locale.size() && locale[index] != '_') {
            continue;
        }
        const auto segment{locale.substr(start, index - start)};
        if (segment.empty() || segment.size() > 8U) {
            return false;
        }
        for (std::size_t offset = 0; offset < segment.size(); ++offset) {
            const char character{segment[offset]};
            const bool alnum = (character >= 'a' && character <= 'z') ||
                               (character >= '0' && character <= '9');
            if (!alnum) {
                return false;
            }
        }
        // The client requests a table by its exact file name and every
        // locale tag it forms is lowercase, so an uppercase letter anywhere
        // (`En_us`, `eN_us`) names a table the client never reads.
        if (std::any_of(segment.begin(), segment.end(), [](char character) {
                return character >= 'A' && character <= 'Z';
            })) {
            return false;
        }
        ++segments;
        start = index + 1U;
    }
    return segments >= 2U && segments <= 3U;
}

auto is_language_table_path(std::string_view path) noexcept -> bool {
    if (!path.starts_with(assets_prefix) || !path.ends_with(json_suffix)) {
        return false;
    }
    const auto body{
        path.substr(assets_prefix.size(),
                    path.size() - assets_prefix.size() - json_suffix.size())};
    const auto slash{body.find('/')};
    if (slash == std::string_view::npos) {
        return false;
    }
    const auto namespace_part{body.substr(0, slash)};
    const auto rest{body.substr(slash + 1U)};
    if (!rest.starts_with(language_directory)) {
        return false;
    }
    const auto locale{rest.substr(language_directory.size())};
    if (locale.empty() || locale.find('/') != std::string_view::npos) {
        return false;
    }
    return resource_location::is_valid_namespace(namespace_part) &&
           is_valid_locale(locale);
}

void language_table::insert(std::string key, std::string text) {
    const auto spot{
        std::ranges::lower_bound(entries_, key, std::less<>{}, &entry::key)};
    if (spot != entries_.end() && spot->key == key) {
        spot->text = std::move(text);
        return;
    }
    entries_.insert(spot, entry{std::move(key), std::move(text)});
}

auto language_table::find(std::string_view key) const noexcept
    -> const entry * {
    const auto spot{
        std::ranges::lower_bound(entries_, key, std::less<>{}, &entry::key)};
    if (spot != entries_.end() && spot->key == key) {
        return &*spot;
    }
    return nullptr;
}

void language_diagnostics::add(language_diagnostic problem) {
    ++total_;
    if (problems_.size() < max_reported) {
        problems_.push_back(std::move(problem));
    }
}

auto parse_language_table(std::string_view text, std::string_view path,
                          std::string_view layer,
                          language_diagnostics *problems)
    -> result<language_table> {
    auto report = [&](std::string_view key, std::string problem) -> error {
        constexpr std::string_view error_prefix{"resource pack: "};
        if (std::string_view{problem}.starts_with(error_prefix)) {
            problem.erase(0, error_prefix.size());
        }
        if (problems != nullptr) {
            problems->add(language_diagnostic{
                .path = std::string{path},
                .layer = std::string{layer},
                .key = diagnostic_key(key),
                .problem = problem,
            });
        }
        return fail(layer, fmt::format("\"{}\": {}", path, problem));
    };
    if (text.size() > max_language_bytes) {
        return std::unexpected{
            report("", fmt::format("language table is {} bytes, above the {} "
                                   "byte limit",
                                   text.size(), max_language_bytes))};
    }
    std::vector<std::string> keys{};
    auto scanned{scan_language_object(text, keys, path, layer, problems)};
    if (!scanned) {
        return std::unexpected{report("", scanned.error().message)};
    }
    // The structural scan proved the document is a flat object of string
    // members; the shared DOM then supplies the values and re-checks depth and
    // UTF-8, so a shape the two readers disagree on aborts rather than merging
    // half a table.
    if (keys.empty()) {
        return std::unexpected{report(
            "", "language table has no entries, so it delivers nothing and "
                "only hides a pack authoring mistake")};
    }
    auto parsed{json::value::parse(text)};
    if (!parsed) {
        return std::unexpected{
            report("", fmt::format("language table is not valid JSON: {}",
                                   parsed.error().message))};
    }
    auto members{parsed->as_object()};
    if (!members) {
        return std::unexpected{
            report("", "language table is not a JSON object")};
    }
    if (members->get().size() != keys.size()) {
        return std::unexpected{
            report("", "language table changed shape between scans")};
    }
    language_table table{};
    for (const auto &[key, value] : members->get()) {
        auto text_value{value.as_string()};
        if (!text_value) {
            return std::unexpected{
                report(key, fmt::format("message \"{}\" is not a string",
                                        diagnostic_key(key)))};
        }
        if (!message_text_valid(text_value.value())) {
            return std::unexpected{
                report(key, fmt::format("message \"{}\" is not usable text "
                                        "(size, encoding, or control bytes)",
                                        diagnostic_key(key)))};
        }
        table.insert(key, std::string{text_value.value()});
    }
    return table;
}

auto merge_language_tables(std::span<const language_table *> layers,
                           language_table &merged) -> result<std::size_t> {
    std::size_t overridden{0};
    for (const language_table *layer : layers) {
        if (layer == nullptr) {
            return std::unexpected{fail("a language layer is null")};
        }
        for (const auto &entry : layer->entries()) {
            if (merged.find(entry.key) != nullptr) {
                ++overridden;
            }
            merged.insert(entry.key, entry.text);
            if (merged.size() > max_merged_entries) {
                return std::unexpected{
                    fail(fmt::format("merged language exceeds the {} entry "
                                     "limit",
                                     max_merged_entries))};
            }
        }
    }
    return overridden;
}

auto compose_resource_pack(const resource_pack_options &options)
    -> result<composed_resource_pack> {
    resource_pack_report ignored{};
    return compose_resource_pack(options, ignored);
}

auto compose_resource_pack(const resource_pack_options &options,
                           resource_pack_report &out)
    -> result<composed_resource_pack> {
    out = resource_pack_report{};
    if (options.layers.empty()) {
        return std::unexpected{fail("no resource-pack layers were given")};
    }
    if (options.pack_format <= 0) {
        return std::unexpected{fail("the pack format must be positive")};
    }
    if ((options.min_format != 0 || options.max_format != 0) &&
        (options.min_format <= 0 || options.max_format < options.min_format)) {
        return std::unexpected{
            fail("the declared pack format range is inconsistent")};
    }
    if (options.description.size() > max_pack_description_bytes ||
        !message_text_valid(options.description)) {
        return std::unexpected{fail("the pack description is not usable text")};
    }
    // A null layer has nothing to contribute, so it is rejected before any
    // bytes are read. Layers that share a source are allowed only when their
    // source subtrees cannot overlap: one pack that nests several independently
    // prioritised trees (a mod bundle holds every mod under `mods/<id>/`) needs
    // one layer per subtree, and a layer that overlaps another would count the
    // same entry twice and make the priority order meaningless. Two prefixes
    // over one source overlap exactly when one is a prefix of the other, and
    // the outer layer escapes that only by excluding a prefix that covers the
    // inner one, so that is the test applied.
    for (std::size_t index{0}; index < options.layers.size(); ++index) {
        const auto &layer{options.layers[index]};
        if (layer.source == nullptr) {
            return std::unexpected{
                fail(layer.label, "the layer has no source pack")};
        }
        for (std::size_t other{0}; other < index; ++other) {
            const auto &earlier{options.layers[other]};
            if (earlier.source != layer.source) {
                continue;
            }
            // The shallower prefix is the outer one; equal prefixes are the
            // same subtree read twice.
            const auto &shorter{
                layer.prefix.size() >= earlier.prefix.size() ? earlier : layer};
            const auto &longer{
                layer.prefix.size() >= earlier.prefix.size() ? layer : earlier};
            if (shorter.prefix == longer.prefix) {
                return std::unexpected{
                    fail(layer.label, "the layer is mounted twice")};
            }
            if (!longer.prefix.starts_with(shorter.prefix)) {
                continue;
            }
            // Exclusion is matched against the path left after the outer prefix
            // is stripped, so the inner subtree is skipped only when what
            // follows the outer prefix inside it matches an exclusion.
            const bool disjoint{std::any_of(
                shorter.exclude_prefixes.begin(),
                shorter.exclude_prefixes.end(),
                [&shorter, &longer](std::string_view excluded) {
                    return longer.prefix.substr(shorter.prefix.size())
                        .starts_with(excluded);
                })};
            if (!disjoint) {
                return std::unexpected{
                    fail(layer.label,
                         fmt::format("the source is mounted twice, at prefix "
                                     "\"{}\" and prefix \"{}\", which overlap",
                                     shorter.prefix, longer.prefix))};
            }
        }
    }

    // Winner per delivered path. `std::map` with `std::less<>` gives path-byte
    // order, which is the emission order, so the result cannot depend on how a
    // container enumerated its entries.
    std::map<std::string, std::vector<std::byte>, std::less<>> files{};
    // Every final archive entry, synthesized language tables and the manifest
    // included, must stay within the ZIP central directory's 16-bit entry
    // count. A rejected insertion fails composition instead of letting the
    // end-of-central-directory record truncate the count.
    const auto add_file =
        [&files](std::string path,
                 std::vector<std::byte> body) -> result<void> {
        if (files.find(path) == files.end() &&
            files.size() >= max_resource_pack_files) {
            return std::unexpected{
                fail(fmt::format("composed pack exceeds the {} file limit",
                                 max_resource_pack_files))};
        }
        files.insert_or_assign(std::move(path), std::move(body));
        return {};
    };
    // (namespace, locale) -> contributing tables in ascending priority.
    struct table_slot {
        std::vector<language_table> tables{};
    };
    std::map<std::pair<std::string, std::string>, table_slot> tables{};
    std::size_t content_bytes{0};

    for (const auto &layer : options.layers) {
        for (const auto &file : layer.source->entries()) {
            std::string_view path{file.path};
            if (!layer.prefix.empty()) {
                if (!path.starts_with(layer.prefix)) {
                    ++out.ignored;
                    continue;
                }
                path.remove_prefix(layer.prefix.size());
            }
            bool excluded{false};
            for (const auto &prefix : layer.exclude_prefixes) {
                if (path.starts_with(prefix)) {
                    excluded = true;
                    break;
                }
            }
            if (excluded) {
                ++out.excluded;
                continue;
            }
            if (!is_safe_relative_path(path)) {
                return std::unexpected{
                    fail(layer.label,
                         fmt::format("the entry \"{}\" is not a safe virtual "
                                     "path",
                                     file.path))};
            }
            if (path == "pack.mcmeta") {
                // The composed pack owns its manifest: a layer's manifest
                // carries that layer's identity and pack format, and shipping
                // several would make the archive ambiguous.
                ++out.ignored;
                continue;
            }
            if (!path.starts_with(assets_prefix)) {
                // `data/` is datapack content and anything else is not read by
                // a client from this archive; both are counted, never emitted.
                ++out.ignored;
                continue;
            }
            const auto after_assets{path.substr(assets_prefix.size())};
            const auto namespace_end{after_assets.find('/')};
            if (namespace_end == std::string_view::npos ||
                namespace_end == 0U) {
                return std::unexpected{fail(
                    layer.label, fmt::format("the asset path \"{}\" has no "
                                             "namespace",
                                             path))};
            }
            const auto namespace_part{after_assets.substr(0, namespace_end)};
            if (!resource_location::is_valid_namespace(namespace_part)) {
                return std::unexpected{
                    fail(layer.label,
                         fmt::format("the asset path \"{}\" has an invalid "
                                     "namespace \"{}\"",
                                     path, namespace_part))};
            }
            // A file inside a language directory whose name is not a locale the
            // client can request is dead weight in every download and almost
            // always an authoring typo such as `en-us.json`, so it is rejected
            // rather than delivered.
            const auto language_slot{fmt::format(
                "{}{}/{}", assets_prefix, namespace_part, language_directory)};
            if (path.starts_with(language_slot)) {
                const auto name{path.substr(language_slot.size())};
                const bool usable{name.size() > json_suffix.size() &&
                                  name.ends_with(json_suffix) &&
                                  is_valid_locale(name.substr(
                                      0, name.size() - json_suffix.size()))};
                if (!usable) {
                    return std::unexpected{fail(
                        layer.label,
                        fmt::format("the language entry \"{}\" is not named "
                                    "after a locale the client can request",
                                    path))};
                }
            }
            if (file.size > max_resource_pack_file_bytes) {
                return std::unexpected{
                    fail(layer.label,
                         fmt::format("\"{}\" is {} bytes, above the {} byte "
                                     "per-file limit",
                                     path, file.size,
                                     max_resource_pack_file_bytes))};
            }
            const bool language{is_language_table_path(path)};
            if (language && path.starts_with(vanilla_language_prefix)) {
                return std::unexpected{fail(
                    layer.label,
                    fmt::format("the layer ships the vanilla language table "
                                "\"{}\"; exclude the vanilla lang prefix "
                                "instead, because language files for the "
                                "vanilla namespace are the client's own",
                                path))};
            }
            if (language && file.size > max_language_bytes) {
                return std::unexpected{
                    fail(layer.label,
                         fmt::format("\"{}\" is {} bytes, above the {} byte "
                                     "language limit",
                                     path, file.size, max_language_bytes))};
            }
            auto read{layer.source->read(file.path)};
            if (!read) {
                return std::unexpected{make_error(
                    read.error().code,
                    fmt::format("resource pack: layer \"{}\" failed to read "
                                "\"{}\": {}",
                                layer.label, file.path, read.error().message))};
            }
            if (read->size() > options.max_content_bytes - content_bytes) {
                return std::unexpected{fail(
                    fmt::format("composed content exceeds the {} byte limit",
                                options.max_content_bytes))};
            }
            content_bytes += read->size();
            if (!language) {
                if (auto added{add_file(std::string{path}, std::move(*read))};
                    !added) {
                    return std::unexpected{std::move(added.error())};
                }
                continue;
            }
            const auto locale_start{path.rfind('/')};
            const auto locale_end{path.rfind('.')};
            const std::string locale{
                path.substr(locale_start + 1U, locale_end - locale_start - 1U)};
            auto parsed{parse_language_table(
                std::string_view{reinterpret_cast<const char *>(read->data()),
                                 read->size()},
                path, layer.label, &out.diagnostics)};
            if (!parsed) {
                return std::unexpected{std::move(parsed.error())};
            }
            tables[{std::string{namespace_part}, locale}].tables.push_back(
                std::move(*parsed));
        }
    }

    // Merge each locale's tables and serialise the result through the shared
    // DOM, whose object order is key-byte ascending: the delivered bytes of a
    // table therefore do not depend on which layer contributed an entry.
    std::size_t messages{0};
    for (auto &[identity, slot] : tables) {
        language_table merged{};
        std::vector<const language_table *> pointers{};
        pointers.reserve(slot.tables.size());
        for (const auto &table : slot.tables) {
            pointers.push_back(&table);
        }
        auto overridden{merge_language_tables(pointers, merged)};
        if (!overridden) {
            return std::unexpected{std::move(overridden.error())};
        }
        messages += merged.size();
        out.languages.push_back(composed_language{
            .namespace_part = identity.first,
            .locale = identity.second,
            .table = std::move(merged),
            .overridden = *overridden,
        });
    }
    for (const auto &language : out.languages) {
        json::value::object_type members{};
        for (const auto &entry : language.table.entries()) {
            members.emplace_hint(members.end(), entry.key,
                                 json::value{entry.text});
        }
        auto body{bytes_of(json::value{std::move(members)}.dump())};
        content_bytes += body.size();
        if (content_bytes > options.max_content_bytes) {
            return std::unexpected{
                fail(fmt::format("composed content exceeds the {} byte limit",
                                 options.max_content_bytes))};
        }
        const auto path{fmt::format("{}{}/{}{}.json", assets_prefix,
                                    language.namespace_part, language_directory,
                                    language.locale)};
        if (auto added{add_file(path, std::move(body))}; !added) {
            return std::unexpected{std::move(added.error())};
        }
    }

    {
        json::value::object_type pack_section{};
        // A composition whose layers contributed no deliverable asset emits no
        // archive at all: a manifest-only pack would make every client download
        // an empty file and revalidate its hash on each reload, so the caller
        // gets an empty pack and withdraws the announcement instead.
        if (files.empty()) {
            return composed_resource_pack{};
        }
        pack_section.emplace(
            "pack_format",
            json::value{static_cast<std::int64_t>(options.pack_format)});
        if (options.min_format != 0 && options.max_format != 0) {
            pack_section.emplace(
                "min_format",
                json::value{static_cast<std::int64_t>(options.min_format)});
            pack_section.emplace(
                "max_format",
                json::value{static_cast<std::int64_t>(options.max_format)});
        }
        pack_section.emplace("description", json::value{options.description});
        json::value::object_type meta{};
        meta.emplace("pack", json::value{std::move(pack_section)});
        if (auto added{add_file("pack.mcmeta",
                                bytes_of(json::value{std::move(meta)}.dump()))};
            !added) {
            return std::unexpected{std::move(added.error())};
        }
    }

    std::vector<std::byte> archive{};
    std::vector<central_record> central{};
    central.reserve(files.size());
    for (const auto &[path, data] : files) {
        central_record record{};
        record.name = path;
        record.uncompressed_size = static_cast<std::uint32_t>(data.size());
        record.crc = zip_crc32(std::span<const std::byte>{data});
        auto compressed{deflate_entry(std::span<const std::byte>{data})};
        record.local_offset = static_cast<std::uint32_t>(archive.size());
        if (compressed.empty()) {
            record.method = 0;
            record.compressed_size = record.uncompressed_size;
        } else {
            record.method = 8;
            record.compressed_size =
                static_cast<std::uint32_t>(compressed.size());
        }
        put_u32(archive, 0x04034b50U);
        put_u16(archive, 20);
        put_u16(archive, 0);
        put_u16(archive, record.method);
        put_u16(archive, 0);
        put_u16(archive, 0x0021);
        put_u32(archive, record.crc);
        put_u32(archive, record.compressed_size);
        put_u32(archive, record.uncompressed_size);
        put_u16(archive, static_cast<std::uint16_t>(path.size()));
        put_u16(archive, 0);
        for (const char character : path) {
            archive.push_back(
                static_cast<std::byte>(static_cast<unsigned char>(character)));
        }
        if (record.method == 8) {
            archive.insert(archive.end(), compressed.begin(), compressed.end());
        } else {
            archive.insert(archive.end(), data.begin(), data.end());
        }
        central.push_back(std::move(record));
    }
    const auto directory_offset{static_cast<std::uint32_t>(archive.size())};
    for (const auto &record : central) {
        put_u32(archive, 0x02014b50U);
        put_u16(archive, 20);
        put_u16(archive, 20);
        put_u16(archive, 0);
        put_u16(archive, record.method);
        put_u16(archive, 0);
        put_u16(archive, 0x0021);
        put_u32(archive, record.crc);
        put_u32(archive, record.compressed_size);
        put_u32(archive, record.uncompressed_size);
        put_u16(archive, static_cast<std::uint16_t>(record.name.size()));
        put_u16(archive, 0);
        put_u16(archive, 0);
        put_u16(archive, 0);
        put_u16(archive, 0);
        put_u32(archive, 0);
        put_u32(archive, record.local_offset);
        for (const char character : record.name) {
            archive.push_back(
                static_cast<std::byte>(static_cast<unsigned char>(character)));
        }
    }
    const auto directory_size{archive.size() - directory_offset};
    put_u32(archive, 0x06054b50U);
    put_u16(archive, 0);
    put_u16(archive, 0);
    put_u16(archive, static_cast<std::uint16_t>(central.size()));
    put_u16(archive, static_cast<std::uint16_t>(central.size()));
    put_u32(archive, static_cast<std::uint32_t>(directory_size));
    put_u32(archive, directory_offset);
    put_u16(archive, 0);

    if (archive.size() > options.max_archive_bytes) {
        return std::unexpected{fail(
            fmt::format("composed archive is {} bytes, above the {} byte limit",
                        archive.size(), options.max_archive_bytes))};
    }

    composed_resource_pack pack_value{};
    pack_value.bytes_ = std::move(archive);
    pack_value.hash_ = sha1_hex(std::span<const std::byte>{pack_value.bytes_});
    pack_value.messages_ = messages;
    pack_value.report_.languages = out.languages;
    pack_value.report_.excluded = out.excluded;
    pack_value.report_.ignored = out.ignored;
    pack_value.report_.diagnostics = out.diagnostics;
    pack_value.report_.files.reserve(files.size());
    for (const auto &[path, data] : files) {
        static_cast<void>(data);
        pack_value.report_.files.push_back(path);
    }
    out.files = pack_value.report_.files;
    for (const auto &language : pack_value.report_.languages) {
        if (pack_value.namespaces_.empty() ||
            pack_value.namespaces_.back() != language.namespace_part) {
            pack_value.namespaces_.push_back(language.namespace_part);
        }
        if (std::find(pack_value.locales_.begin(), pack_value.locales_.end(),
                      language.locale) == pack_value.locales_.end()) {
            pack_value.locales_.push_back(language.locale);
        }
    }
    std::ranges::sort(pack_value.locales_);
    return pack_value;
}

auto resource_pack_hash(std::span<const std::byte> data) -> std::string {
    return sha1_hex(data);
}

auto resource_pack_id(std::string_view seed) -> std::array<std::uint8_t, 16> {
    // Java's `UUID.nameUUIDFromBytes`: MD5 of the bytes, then version 3 and the
    // RFC 4122 variant bits forced. Reproduced locally so a pack keeps one
    // identity across hosts, which is what lets a client see a republished pack
    // as an update to the pack it already has rather than a second pack.
    const auto bytes{core::hash::md5(seed)};
    std::array<std::uint8_t, 16> out{};
    for (std::size_t index = 0; index < 16U; ++index) {
        out[index] = std::to_integer<std::uint8_t>(bytes[index]);
    }
    out[6] = static_cast<std::uint8_t>((out[6] & 0x0FU) | 0x30U);
    out[8] = static_cast<std::uint8_t>((out[8] & 0x3FU) | 0x80U);
    return out;
}

} // namespace refrain::data
