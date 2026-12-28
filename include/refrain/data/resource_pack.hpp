// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/data/vfs.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace refrain::data {

inline constexpr std::string_view vanilla_language_prefix{
    "assets/minecraft/lang/"};
inline constexpr std::size_t max_language_bytes{4U * 1024U * 1024U};
inline constexpr std::size_t max_language_entries{64U * 1024U};
inline constexpr std::size_t max_message_key_bytes{512U};
inline constexpr std::size_t max_message_text_bytes{16U * 1024U};
inline constexpr std::size_t max_merged_entries{256U * 1024U};
inline constexpr std::size_t max_pack_description_bytes{4096U};
/// Hard ceiling on entries in one composed archive. The ZIP central directory
/// addresses entries with 16-bit counters, so the limit is the format's, not a
/// tuning choice: a pack that would exceed it fails composition instead of
/// emitting an archive readers reject.
inline constexpr std::size_t max_resource_pack_files{65535U};
/// Ceiling on one delivered file, independent of the language-table budget, so
/// a single oversized texture cannot consume the whole archive allowance.
inline constexpr std::size_t max_resource_pack_file_bytes{16U * 1024U * 1024U};

/// Validate a translatable message key. A key is two or more
/// dot-separated segments of `[A-Za-z0-9_-]`, with at least one dot, which is
/// the shape every generated translation key in the game's own tables has
/// (`death.attack.explosion`, `commands.summon.failed`). Rejecting anything
/// else at the boundary keeps a mod-authored key from producing a table entry
/// no client lookup can ever form.
[[nodiscard]] auto is_valid_message_key(std::string_view key) noexcept -> bool;

/// Validate a locale tag: two to three underscore-separated lowercase
/// alphanumeric segments, each one to eight characters (`en_us`, `es_ar`,
/// `zh_hant_cn`). An uppercase letter anywhere names a table the client never
/// requests. Underscores rather than hyphens match the file names the client
/// actually requests.
[[nodiscard]] auto is_valid_locale(std::string_view locale) noexcept -> bool;

/// Decide whether a virtual path is a language table that composition must
/// merge, in the form `assets/<namespace>/lang/<locale>.json` with a valid
/// namespace and locale.
[[nodiscard]] auto is_language_table_path(std::string_view path) noexcept
    -> bool;

/// One locale's merged translations, kept in key-byte order so serialising a
/// table is reproducible. `insert` replaces an existing key rather than
/// appending, which is what makes merge order irrelevant to the result.
class [[gnu::visibility("default")]] language_table final {
  public:
    struct entry {
        std::string key{};
        std::string text{};

        bool operator==(const entry &) const = default;
    };

    language_table() = default;

    void insert(std::string key, std::string text);
    [[nodiscard]] auto find(std::string_view key) const noexcept
        -> const entry *;
    [[nodiscard]] auto entries() const noexcept -> const std::vector<entry> & {
        return entries_;
    }
    [[nodiscard]] auto size() const noexcept -> std::size_t {
        return entries_.size();
    }

    bool operator==(const language_table &) const = default;

  private:
    std::vector<entry> entries_{};
};

/// One layer's contribution to a composed pack. `source` is borrowed for the
/// call, `label` names the layer in errors and diagnostics, and
/// `exclude_prefixes` drops entries whose virtual path starts with one of them.
/// Layers are ordered ascending by priority: a later layer overrides an earlier
/// one for both file entries and language-table keys.
///
/// `prefix` renames the layer: when it is non-empty, an entry is delivered only
/// if its path starts with `prefix`, and the delivered path is the remainder. A
/// mod bundle nests its files under the bundle directory
/// (`mods/<mod id>/assets/...`), so the prefix `mods/<mod id>/` presents that
/// tree at the archive-root paths the client reads. An entry outside `prefix`
/// is counted as ignored; a layer whose whole tree lies outside it contributes
/// nothing.
///
/// One source may back several layers so that a bundle can promote each of its
/// nested trees separately, but their source subtrees must not overlap: two
/// prefixes over the same source are accepted only when neither contains the
/// other, or when the outer layer excludes a prefix that covers the inner one.
/// Overlapping layers would read the same entry twice and make the priority
/// order meaningless, and the same prefix twice over one source is always
/// rejected.
struct resource_pack_layer {
    const pack *source{nullptr};
    std::string_view label{};
    std::string_view prefix{};
    std::vector<std::string_view> exclude_prefixes{};
};

/// One rejected table entry. Carrying the path and layer name lets an operator
/// find the pack that needs a fix without rerunning the build.
struct language_diagnostic {
    std::string path{};
    std::string layer{};
    std::string key{};
    std::string problem{};
};

/// Diagnostics collected while composing, bounded by `max_reported`; `total()`
/// reports how many problems occurred, including the suppressed tail.
class [[gnu::visibility("default")]] language_diagnostics final {
  public:
    static inline constexpr std::size_t max_reported{16U};

    void add(language_diagnostic problem);
    [[nodiscard]] auto problems() const noexcept
        -> const std::vector<language_diagnostic> & {
        return problems_;
    }
    [[nodiscard]] auto total() const noexcept -> std::size_t { return total_; }

  private:
    std::vector<language_diagnostic> problems_{};
    std::size_t total_{0};
};

/// Parse and validate one language document. A failure returns an error whose
/// message names the offending key or shape defect, and also records a
/// diagnostic when `problems` is supplied; a malformed table aborts a build
/// rather than silently dropping its translations, because a partially loaded
/// table shows untranslated text with no way to tell why.
///
/// Composition also rejects any entry inside `assets/<namespace>/lang/` that is
/// not named after a requestable locale, because such a file is never read by a
/// client and usually means the author misspelled a locale.
///
/// Rules: the document is a non-empty flat JSON object of string values within
/// the language size and entry caps; a key must be a valid message key, appear
/// at most once after escape normalisation, and carry valid UTF-8 text within
/// the text cap; the reserved vanilla language prefix is not rejected here
/// (that belongs to the layer's exclusion policy). An empty table is rejected
/// because it delivers nothing and hides an authoring mistake.
[[nodiscard]] auto parse_language_table(
    std::string_view text, std::string_view path, std::string_view layer,
    language_diagnostics *problems = nullptr) -> result<language_table>;

/// Merge tables in ascending priority into `merged`, overriding existing keys.
/// Returns the number of keys a later layer replaced, which is the signal an
/// operator needs when two packs translate the same key differently.
[[nodiscard]] auto
merge_language_tables(std::span<const language_table *> layers,
                      language_table &merged) -> result<std::size_t>;

/// Options for one composition. `layers` are ascending by priority and must be
/// non-empty. The format fields go into `pack.mcmeta` exactly as the game names
/// them; `min_format`/`max_format` may be zero to omit the range and let the
/// client accept the pack on `pack_format` alone.
struct resource_pack_options {
    std::vector<resource_pack_layer> layers{};
    std::string_view description{};
    int pack_format{97};
    int min_format{0};
    int max_format{0};
    std::size_t max_archive_bytes{256U * 1024U * 1024U};
    std::size_t max_content_bytes{256U * 1024U * 1024U};
};

/// A merged language table as composition produced it.
struct composed_language {
    std::string namespace_part{};
    std::string locale{};
    language_table table{};
    std::size_t overridden{0};
};

/// What composition decided about the delivered bytes. The vectors are in
/// delivered order (path-byte order for files, then namespace and locale order
/// for languages).
struct resource_pack_report {
    std::vector<std::string> files{};
    std::vector<composed_language> languages{};
    /// Entries a layer excluded by policy.
    std::size_t excluded{0};
    /// Entries present in a layer but not deliverable in a composed pack, such
    /// as a layer's own manifest.
    std::size_t ignored{0};
    language_diagnostics diagnostics{};
};

/// One composed pack: the archive bytes plus the identity derived from them.
class [[gnu::visibility("default")]] composed_resource_pack final {
  public:
    composed_resource_pack() = default;

    [[nodiscard]] auto bytes() const noexcept -> std::span<const std::byte> {
        return std::span<const std::byte>{bytes_};
    }
    /// True when no layer contributed a deliverable asset. Composition then
    /// emits no archive at all: a manifest-only pack would make every client
    /// download an empty file and revalidate its hash on each reload, so a
    /// caller with an empty pack withdraws any announcement instead of pushing
    /// one. An empty pack has no hash.
    [[nodiscard]] auto empty() const noexcept -> bool { return bytes_.empty(); }
    /// Lowercase 40-character SHA-1 of `bytes()`. The client reports this value
    /// back to the server, so it is the pack's identity on the wire.
    [[nodiscard]] auto hash() const noexcept -> const std::string & {
        return hash_;
    }
    [[nodiscard]] auto report() const noexcept -> const resource_pack_report & {
        return report_;
    }
    [[nodiscard]] auto message_count() const noexcept -> std::size_t {
        return messages_;
    }
    /// Namespaces that contributed a language table, sorted and unique.
    [[nodiscard]] auto namespaces() const noexcept
        -> const std::vector<std::string> & {
        return namespaces_;
    }
    /// Locales present in the pack, sorted and unique.
    [[nodiscard]] auto locales() const noexcept
        -> const std::vector<std::string> & {
        return locales_;
    }

    bool operator==(const composed_resource_pack &) const = default;

  private:
    friend auto compose_resource_pack(const resource_pack_options &options,
                                      resource_pack_report &out)
        -> result<composed_resource_pack>;

    std::vector<std::byte> bytes_{};
    std::string hash_{};
    resource_pack_report report_{};
    std::size_t messages_{0};
    std::vector<std::string> namespaces_{};
    std::vector<std::string> locales_{};
};

/// Compose layers into one deterministic, client-compatible resource pack.
///
/// Determinism is a contract, not a nicety: the delivered SHA-1 is the pack's
/// wire identity, and an unstable hash makes every client re-download the pack
/// on each push. Two composition calls over equal layers therefore produce
/// byte-identical archives regardless of the order file system or archive
/// enumeration returned them, because entries are emitted in path-byte order
/// with a fixed timestamp and pinned compression settings. `data/` trees are
/// datapack content and are never copied into a resource pack.
///
/// The result carries the archive bytes, the SHA-1 hash, and a report of what
/// was merged. A rejected input returns an error naming the layer, path or key
/// that caused it.
[[nodiscard]] auto compose_resource_pack(const resource_pack_options &options)
    -> result<composed_resource_pack>;

/// Compose and also receive the full report, including per-locale merge counts
/// and diagnostics, which callers logging composition want even when they
/// discard the pack.
[[nodiscard]] auto compose_resource_pack(const resource_pack_options &options,
                                         resource_pack_report &out)
    -> result<composed_resource_pack>;

/// Lowercase 40-character SHA-1 hex of `data`, the digest a resource-pack
/// client compares against. Exposed so a host delivering an archive can
/// re-verify that the bytes it publishes still hash to the identity it
/// announced: the digest is a cache identity token, not an authentication tag,
/// and a mismatch means the announced pack and the served file are different
/// content.
[[nodiscard]] auto resource_pack_hash(std::span<const std::byte> data)
    -> std::string;

/// Derive the stable pack UUID for `seed`. Identity is a version-3 (MD5) UUID
/// computed by name, reproduced here so a pack keeps one UUID across rebuilds
/// and hosts, which is what lets a client treat a republished pack as an update
/// to the pack it already has instead of a second pack.
[[nodiscard]] auto resource_pack_id(std::string_view seed)
    -> std::array<std::uint8_t, 16>;

} // namespace refrain::data
