// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/core/error.hpp>
#include <refrain/data/checksum.hpp>
#include <refrain/mod/config_overlay.hpp>
#include <refrain/mod/gamepack.hpp>
#include <refrain/mod/mod_ref.hpp>
#include <refrain/mod/origin.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace refrain::mod {

// Mod auto-discovery + `mods.lock`, the disk half of the mod
// subsystem. This layer is pure manifest bookkeeping on top of
// `refrain/mod` (gamepack/manifest primitives): it never loads code and
// never writes outside the lock file itself.
//
// Flow (per server/instance start):
//   1. the host names every content store that contributes installed mods
//      (`scan_installed()` roots) and the embedded builtin image;
//   2. `scan_installed()` reads `<store>/mods/<id>/<version>.json` install
//      receipts, reads the packaged `manifest.toml` back from the content
//      store, verifies it against the receipt and reports the winning
//      candidate per id plus the shadowed (lower-priority) ones. A directory
//      under `mods/` is never a candidate: the receipt is the one and only
//      external load source;
//   3. `resolve()` combines the gamepack's explicit `[mods].list` pins with
//      the installed candidates (only when `gamepack.auto_scan = true`),
//      enforces version/ABI/dependency/cycle rules and produces a `mod_lock`;
//   4. `write_mod_lock()`/`read_mod_lock()` persist and re-verify the lock,
//      `verify_mod_lock()` compares a stored lock against a fresh catalog.
//
// `scan()`/`scan_mods_tree()` remain a *manifest-tree inspector* for developer
// tooling (`refrain-tools mods check`): they read source manifests from disk
// and never produce a load candidate for the runtime.
//
// Determinism and identity: origins are host-observed tiers
// `builtin < first_party < user` (an install receipt records the tier observed
// at install time); winners are chosen by that fixed priority, results are
// sorted by id and the BLAKE3 `fingerprint()` over the canonical lock text
// (gamepack id@version + per-mod id/version/abi/origin/manifest hash) is the
// stable composition identity used by world metadata. Paths are host-local
// audit data and are deliberately not part of the fingerprint (a relocatable
// instance keeps the same world identity).
//
// Install receipt layout (the runtime catalog):
//   <store>/mods/<id>/<version>.json      receipt (`mod::read_receipt`)
//   <store>/content/blobs.idx             CAS blob table for the members

/// Where a mod's files come from (the package source the host reads through).
/// The builtin image seeds `builtin` candidates; `scan_installed()` produces
/// `rfmod` candidates resolved through an install receipt and the CAS.
/// `directory` is the manifest-tree inspector's source: it is produced by
/// `scan()`/`scan_mods_tree()` only and is not a runtime load path.
enum class package_kind : std::uint8_t {
    builtin = 0,   ///< manifest/data live in the embedded RFSI image
    directory = 1, ///< `<mods_dir>/<id>/` tree (developer inspection only)
    rfmod = 2,     ///< installed `.rfmod`: receipt + CAS, the runtime source
};

[[nodiscard]] auto to_string(package_kind kind) noexcept -> std::string_view;

/// One installed mod tree to scan. `path` is the root that contains the
/// `mods/` directory (`<path>/mods/<id>/manifest.toml`), given as a host path;
/// '/' and '\\' separators are both accepted and the reported manifest paths
/// are normalized to '/'.
struct discovery_root {
    std::string path{};
    mod_origin origin{mod_origin::builtin};
};

struct discover_options {
    /// Reject (instead of skipping) entries under `mods/` that are not mod
    /// directories with a `manifest.toml` (files, empty dirs, `.rfmod` files).
    bool strict_entries{false};
    /// Reject a directory under `mods/` that has no `manifest.toml`, while
    /// still skipping top-level non-directory entries (README, `.gitkeep`).
    /// `refrain-tools mods check` uses this: a half-installed mod directory is
    /// a broken tree, but repository metadata files are not.
    bool require_manifest_in_directories{false};
    /// Reject a root without a `mods/` subdirectory instead of treating it as
    /// an empty tree (a root that itself cannot be listed is always an error).
    bool require_mods_dir{false};
    /// `resolve()`: a present optional dependency whose version does not match
    /// its declared range is a `version_mismatch`. When false,
    /// optional mismatches are ignored.
    bool check_optional_requirements{true};
};

/// A candidate that lost to the reported winner for the same id (same id
/// provided by a lower-priority origin, or a case-only variant of the id).
struct shadowed_mod {
    mod_origin origin{mod_origin::builtin};
    std::string version{};
    std::string path{};
    data::digest32 manifest_hash{};
};

/// One discovered mod. `version` is the manifest's SemVer text (validated by
/// the manifest parser); `path` is `<root>/mods/<id>/manifest.toml` with '/'
/// separators (a pseudo path for builtin-image candidates).
///
/// This is the single catalog record every composition consumer reads: `scan()`
/// fills it from disk, the builtin image seeds it from the loaded host, and
/// `resolve()` turns it into a `composition`. Fields mirror the manifest so a
/// caller (e.g. `refrain-tools mods check`) never needs a second parser.
struct candidate {
    std::string id{};
    std::string version{};
    std::uint32_t abi{0};
    mod_origin origin{mod_origin::builtin};
    mod::manifest_side side{mod::manifest_side::both};
    mod::manifest_meta meta{};
    /// Manifest `[provides]` contract ids (the declared provider roles).
    std::vector<std::string> provides{};
    /// Manifest `[contracts]` custom service declarations.
    std::vector<mod::contract_definition> contracts{};
    /// Manifest `[contract_requires]` custom service requirements.
    std::vector<mod::contract_requirement> contract_requires{};
    /// Manifest `[submods]` activation descriptors (no apply callback; the
    /// host or composition scope supplies that). Configuration overlays
    /// validate their layers against these descriptors.
    std::vector<montage::submod_descriptor> submods{};
    std::string path{};
    data::digest32 manifest_hash{};
    std::vector<mod::mod_requirement> required{};
    std::vector<mod::mod_requirement> optional{};
    /// Where the host reads the package from.
    package_kind kind{package_kind::directory};
    /// Present for external (loadable) mods, mirroring the manifest `[entry]`
    /// table. Internal/static mods have no entry.
    std::optional<mod::manifest_entry_point> entry{};
    /// Lower-priority candidates for the same id that lost during `scan()`.
    /// `resolve()` decides whether that shadowing is a failure or a warning
    /// (gamepack `[policy].conflict`).
    std::vector<shadowed_mod> shadowed{};

    [[nodiscard]] auto is_external() const noexcept -> bool {
        return entry.has_value();
    }
};

/// Historical name of `candidate` (kept while callers migrate; new code uses
/// `candidate`).
using discovered_mod = candidate;

/// Scan every root and return one winning candidate per mod id, sorted by
/// (id, origin). Errors are values:
///  * `invalid_argument` for empty roots/options misuse;
///  * `io_error` for a missing/unreadable root or `mods/` directory
///    (`require_mods_dir`) and unreadable manifests;
///  * `parse_error` for malformed manifests or `<dir>` != manifest id;
///  * `already_exists` when the same id (case-insensitively) is installed
///    twice within one origin.
[[nodiscard]] auto scan(std::span<const discovery_root> roots,
                        const discover_options &options = {})
    -> result<std::vector<discovered_mod>>;

/// Scan one `<mods_dir>/<id>/manifest.toml` tree directly (the `--mods <dir>`
/// form used by `refrain-tools mods check`). Same single scanner as `scan()`:
/// only the root construction differs (`<mods_dir>` instead of
/// `<root>/mods`).
[[nodiscard]] auto scan_mods_tree(std::string_view mods_dir,
                                  mod_origin origin = mod_origin::builtin,
                                  const discover_options &options = {})
    -> result<std::vector<discovered_mod>>;

/// Stable per-mod audit text for one candidate. Byte-identical to
/// `mod::format_mod_manifest()` for the same manifest, so `refrain-tools
/// mods check` (which goes through `scan()`) keeps its stable output
/// without re-reading the manifest.
[[nodiscard]] auto format_candidate(const candidate &mod) -> std::string;

/// Scan install receipts of one or more content stores into the runtime
/// catalog (the only external mod load source).
///
/// Each root is a content store root:
/// `<root>/mods/<id>/<version>.json` receipts plus `<root>/content/blobs.idx`
/// for the packaged members. For every receipt the packaged `manifest.toml` is
/// read back from the CAS and checked against `manifest_blake3` (a receipt that
/// does not describe the stored bytes is a damaged store, not a mod), then
/// parsed into a candidate with `kind = package_kind::rfmod` and
/// `path` = the receipt path. The recorded `origin` (host-observed at install
/// time) is authoritative. Candidates from all roots are merged by the same
/// origin/version/shadow rules as `scan()`.
///
/// Errors are values: `invalid_argument` for an empty root path or unsafe
/// ids/versions, `io_error` for a missing/unreadable root (`require_mods_dir`)
/// or an unreadable CAS member, `parse_error` for a corrupt receipt/manifest,
/// `not_found` when a receipt has no blob table or its manifest blob is
/// missing, `already_exists` for two receipts of the same `(id, version)`.
/// A store without receipts is an empty catalog.
[[nodiscard]] auto scan_installed(std::span<const std::string> store_roots,
                                  const discover_options &options = {})
    -> result<std::vector<candidate>>;

// ---------------------------------------------------------------------------
// package file collection (single walker for builtin image / `.rfmod` pack)
// ---------------------------------------------------------------------------

/// One file of a mod package: '/'-normalized path relative to the mod root.
struct package_file {
    std::string path{};
    std::vector<std::byte> data{};
};

struct package_collect_options {
    /// Prefix used by diagnostics, e.g. "rfmod pack" or "builtin image".
    std::string_view error_prefix{"package"};
    /// When non-empty, only these top-level directories are walked (all other
    /// top-level entries are ignored except `extra_root_files`). Empty = walk
    /// the whole mod directory.
    std::span<const std::string_view> roots{};
    /// Top-level directories that are never shipped (e.g. `src/`: the mod's
    /// native code is linked into the host).
    std::span<const std::string_view> exclude_roots{};
    /// Extra top-level files to include when present (e.g. LICENSE/NOTICE).
    std::span<const std::string_view> extra_root_files{};
    std::size_t max_file_bytes{64ULL * 1024ULL * 1024ULL};
    std::size_t max_files{4096};
    /// Include `manifest.toml` in the result (the `.rfmod` writer rebuilds it,
    /// so packing passes `false`).
    bool include_manifest{true};
    /// Skip dotfiles/dot directories (VCS metadata, editor droppings).
    bool skip_dotfiles{true};
    /// Fail with `permission_denied` when a symlink is encountered instead of
    /// skipping it.
    bool reject_symlinks{true};
    /// Fail with `invalid_argument` for non-regular files (FIFO/device).
    bool reject_special_files{true};
};

/// Walk one mod directory and read every shippable file. This is the single
/// file collector used by `refrain-tools builtin image` and
/// `refrain-tools mods pack`; no other code walks a mod tree.
///
/// The result is sorted by path. Errors:
///  * `invalid_argument` for an empty directory, an unsafe relative path, a
///    file over `max_file_bytes`, too many files or a non-regular file;
///  * `permission_denied` for a symlink when `reject_symlinks` is set;
///  * `not_found` when `include_manifest` is set and `manifest.toml` is
///    missing;
///  * `io_error` for unreadable directories/files.
[[nodiscard]] auto
collect_package_files(std::string_view mod_directory,
                      const package_collect_options &options = {})
    -> result<std::vector<package_file>>;

/// Current `mods.lock` format version. The optional `overlay` key in `[lock]`
/// was added without a version bump because older locks remain readable; an
/// older binary rejects a lock that carries `overlay` as an unknown key and
/// fails closed instead of ignoring the configuration identity.
inline constexpr std::uint16_t mod_lock_format_version{1};

/// One resolved/active mod entry of `mods.lock` (canonical, sorted by id).
struct locked_mod {
    std::string id{};
    std::string version{}; ///< SemVer 2.0.0 text
    std::uint32_t abi{0};
    mod_origin origin{mod_origin::builtin};
    std::string path{}; ///< host-local manifest path (audit only)
    data::digest32 manifest_hash{};

    friend auto operator==(const locked_mod &, const locked_mod &)
        -> bool = default;
};

/// Deterministic resolution result written to `mods.lock`.
///
/// The fingerprint is BLAKE3 (lowercase hex) over `canonical_text()`; it is
/// the composition identity consumed by world metadata/handshake later. It
/// intentionally excludes host-local `path` values and warnings so that the
/// same mod composition resolved in a different instance directory yields the
/// same identity.
struct mod_lock {
    std::uint16_t format_version{mod_lock_format_version};
    std::string gamepack_id{};
    std::string gamepack_version{};
    /// Build profile and build id that wrote the lock. Both are part of the
    /// lock format; a value that differs from the running binary is refused as
    /// a mixed-profile lock.
    std::string profile{};
    std::string build_id{};
    /// Selected mods, sorted by id.
    std::vector<locked_mod> mods{};
    /// Lowercase BLAKE3 hex digest of the effective configuration overlay,
    /// empty when no overlay changes the effective composition. It is part of
    /// `canonical_text()` and therefore of the composition identity.
    std::string overlay_digest{};
    /// Resolution warnings (shadowed candidates, optional deps), audit only:
    /// emitted as comments in the TOML and not covered by the fingerprint.
    std::vector<std::string> warnings{};

    /// Canonical multi-line text hashed by `fingerprint()`:
    /// `refrain-mods-lock` header, format version, gamepack `id@version` and
    /// an optional `overlay=<digest>` line when the effective configuration
    /// overlay deviates, followed by one
    /// `mod <id> <version> <abi> <origin> <manifest hash>` line per mod
    /// (id-sorted). Documented so external tools can recompute the identity.
    [[nodiscard]] auto canonical_text() const -> std::string;

    /// BLAKE3 over `canonical_text()`, lowercase hex (64 chars).
    [[nodiscard]] auto fingerprint() const -> std::string;

    /// Deterministic TOML serialization:
    ///   `[lock]` format_version / gamepack_id / gamepack_version / fingerprint
    ///   plus optional overlay
    ///   `[mods."<id>"]` version / abi / origin / path / manifest_hash
    /// Tables only (no array-of-tables); warnings become leading comments.
    /// `abi` is a TOML string (manifest convention) so ids containing dots can
    /// be read back through literal key paths.
    [[nodiscard]] auto to_toml() const -> std::string;

    friend auto operator==(const mod_lock &, const mod_lock &)
        -> bool = default;
};

/// One package-provided loader instance the resolved composition declares.
/// `provider` is the canonical `id@version` reference of the mod that runs the
/// bootstrap phase and registers the loader instance.
struct resolved_loader {
    std::string id{};
    std::string provider{};

    friend auto operator==(const resolved_loader &, const resolved_loader &)
        -> bool = default;
};

/// One fully resolved composition: the single output of the mod pipeline
/// (`catalog → resolve → select → load → activate`).
///
/// It inherits `mod_lock` because the lock text is the deterministic identity
/// half of the composition (`canonical_text()`/`fingerprint()` are the stable
/// contract); the additional members are what the host needs to load
/// and activate providers.
struct composition : public mod_lock {
    /// Gamepack manifest the composition was resolved from.
    mod::gamepack_spec spec{};
    /// Selected mods in deterministic topological order (dependencies first;
    /// gamepack `[mods].list` declaration order breaks ties for pinned mods,
    /// auto-scanned-only mods follow in id order).
    std::vector<candidate> load_order{};
    /// Provider selection (`mod::select_providers`) for every `[providers]`
    /// key, sorted by service.
    std::vector<mod::resolved_provider> providers{};
    /// Package-provided loader instances (`[loaders]`), sorted by loader id.
    /// The named provider mods are loaded in a bootstrap phase before the rest
    /// of the composition; every mod that names one of these ids is ordered
    /// after its provider.
    std::vector<resolved_loader> loaders{};
    /// True for a manifest-level preview (no package/disk verification): the
    /// gamepack's declared list only, used by `gamepack check|dump` and
    /// `--dump-gamepack`. Never fed to the host.
    bool preview{false};
    /// Effective configuration overlay resolved for this composition, when
    /// the configuration directory supplied any layer.
    std::optional<config_overlay> overlay{};

    [[nodiscard]] auto provider(std::string_view service) const noexcept
        -> const mod::resolved_provider *;
    /// Resolved loader declared for `loader_id`, or nullptr.
    [[nodiscard]] auto loader(std::string_view loader_id) const noexcept
        -> const resolved_loader *;
    [[nodiscard]] auto find(std::string_view id) const noexcept
        -> const candidate *;

    /// Stable human-readable plan, byte-identical to
    /// `mod::startup_plan::format()`.
    [[nodiscard]] auto format() const -> std::string;
};

/// Resolve the gamepack composition against a scan result (the runtime path).
///
/// Explicit `[mods].list` pins are authoritative: every pinned id must be
/// discovered, its version must equal the pin exactly and its ABI must equal
/// `spec.abi`, otherwise `not_found`/`version_mismatch` is returned. Pins are
/// selected first; `spec.auto_scan = true` then adds every other discovered mod
/// (auto_scan = false keeps only the pins). Shadowed candidates are a hard
/// `already_exists` under `policy.conflict = "fail"`; under `"explicit"` the
/// higher origin wins and a warning is recorded when
/// `policy.allow_custom_override` is set, otherwise the override is refused.
/// The selected set must satisfy every manifest `[requires]` range (missing ->
/// `not_found`, out-of-range -> `version_mismatch`) and must be acyclic
/// (`mod_error`); `[optional_requires]` are version-checked when present and
/// tolerated when absent. Providers are selected with
/// `mod::select_providers()`. The returned lock is id-sorted and ready for
/// `write_mod_lock()`; `load_order` is dependency-ordered for the host.
[[nodiscard]] auto
resolve(const mod::gamepack_spec &spec, std::span<const candidate> discovered,
        const discover_options &options = {},
        std::span<const std::string_view> required_services = {})
    -> result<composition>;

/// Manifest-level preview: resolve the gamepack's own `[mods].list` and
/// `[providers]` without touching packages (the manifest-level
/// resolver). Used by `refrain-tools gamepack
/// check|dump` and `refrain-server --dump-gamepack`, which must work without a
/// built-in image. An empty `[mods].list` is rejected (`unsupported` when
/// auto_scan is on, `invalid_argument` otherwise).
[[nodiscard]] auto
preview_composition(const mod::gamepack_spec &spec,
                    std::span<const std::string_view> required_services = {})
    -> result<composition>;

struct composition_load_options {
    /// Built-in RFSI image to seed origin=builtin candidates (server/tests have
    /// it embedded; tools may read it from a file). Empty = no builtin seed.
    std::span<const std::byte> builtin_image{};
    /// Host side checked by the gamepack parser ("server"/"client").
    std::string_view host_side{"server"};
    /// `[providers]` keys the host cannot start without.
    std::span<const std::string_view> required_services{};
    /// Discovery options for `scan()`.
    discover_options discovery{};
    /// Override `gamepack.auto_scan` (CLI `--auto-scan` / `--no-auto-scan`).
    /// Unset keeps the manifest value.
    std::optional<bool> auto_scan{};
};

/// Read `gamepack_path`, scan `roots`, seed the builtin candidates from
/// `options.builtin_image` and resolve everything into one composition. This is
/// the manifest-tree composition entry point (`refrain-tools` development
/// flows); the server resolves installed receipts instead.
[[nodiscard]] auto load_composition(
    std::string_view gamepack_path, std::span<const discovery_root> roots,
    const composition_load_options &options = {}) -> result<composition>;

/// `load_composition()` with an already-parsed gamepack spec (avoids a second
/// parse when the caller needed `auto_scan` before deciding whether to scan).
[[nodiscard]] auto resolve_composition(
    const mod::gamepack_spec &spec, std::span<const discovery_root> roots,
    const composition_load_options &options = {}) -> result<composition>;

/// Resolve the runtime composition from installed receipts.
///
/// Catalog = builtin image candidates (`options.builtin_image`) + every
/// candidate reported by `scan_installed(store_roots)`. Nothing is read from a
/// `mods/<id>/` directory. The rest of the pipeline is shared with
/// `resolve_composition()` (pins, dependencies, providers, load order), so the
/// two entry points cannot drift.
[[nodiscard]] auto resolve_installed_composition(
    const mod::gamepack_spec &spec, std::span<const std::string> store_roots,
    const composition_load_options &options = {}) -> result<composition>;

/// Enumerate the builtin image's mod manifests (`mods/<id>/manifest.toml`) as
/// origin=builtin candidates. The image is read-only and never copied.
[[nodiscard]] auto scan_builtin_image(std::span<const std::byte> image)
    -> result<std::vector<candidate>>;

/// Write `<path>` atomically (tmp + fsync + rename via core::io).
[[nodiscard]] auto write_mod_lock(std::string_view path, const mod_lock &lock)
    -> status;

/// Read + structurally validate a `mods.lock` and re-verify its fingerprint.
/// Errors: `io_error` for unreadable files, `version_mismatch` for an
/// unsupported `format_version`, `parse_error` for everything else (unknown
/// tables/keys, bad SemVer/origin/hash, tampered fingerprint).
/// Warnings are comments and are therefore empty after a round-trip.
[[nodiscard]] auto read_mod_lock(std::string_view path) -> result<mod_lock>;

/// Compare a stored lock against a fresh `scan()` result: ids, exact SemVer
/// versions, ABIs, origins and manifest hashes must match (paths are
/// host-local and may move). Drift is reported as `version_mismatch` with
/// detail; a duplicate id in `discovered` is `already_exists`.
[[nodiscard]] auto verify_mod_lock(const mod_lock &lock,
                                   std::span<const discovered_mod> discovered)
    -> status;

/// Stable multi-line audit dump (server startup log / `refrain-tools mods
/// list`): gamepack id@version, fingerprint and every mod with origin/hash.
[[nodiscard]] auto format_mod_lock(const mod_lock &lock) -> std::string;

/// Id-sorted difference between a stored lock and a freshly resolved one: one
/// line per added, removed or changed mod (`version drift`, `abi drift`,
/// `origin drift`, `manifest hash drift`) plus the gamepack and fingerprint
/// change. Host-local `path` values are not compared, so moving an instance
/// never shows up as drift. A lock that matches `resolved` formats as a single
/// `no drift` line; the comparison itself is never silent.
[[nodiscard]] auto format_lock_drift(const mod_lock &stored,
                                     const mod_lock &resolved) -> std::string;

} // namespace refrain::mod
