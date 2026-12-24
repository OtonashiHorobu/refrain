// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// Dedicated server composition root: CLI -> logging -> gamepack
// load/validate/resolve -> content/mods -> optional headless runtime. The
// runtime (`--world`) owns the fixed 20 Hz tick loop, the plain console queue
// and the watchdog; sim/protocol providers plug into it.
// `--dump-gamepack` exposes the resolved composition for CI and the
// dual-provider smoke test.

#include <refrain/app/composition.hpp>
#include <refrain/app/composition_scope.hpp>
#include <refrain/app/host_context.hpp>
#include <refrain/app/mod_profile.hpp>
#include <refrain/app/services.hpp>
#include <refrain/builtin/image.hpp>
#include <refrain/contracts/abi.hpp>
#include <refrain/contracts/services/runtime.hpp>
#include <refrain/core/banner.hpp>
#include <refrain/core/config.hpp>
#include <refrain/core/io.hpp>
#include <refrain/core/log.hpp>
#include <refrain/core/version.hpp>
#include <refrain/data/builtin_image.hpp>
#include <refrain/data/checksum.hpp>
#include <refrain/data/content_maintenance.hpp>
#include <refrain/data/content_pack.hpp>
#include <refrain/data/content_view.hpp>
#include <refrain/data/datapack.hpp>
#include <refrain/data/path.hpp>
#include <refrain/data/signature.hpp>
#include <refrain/data/vfs.hpp>
#include <refrain/host/core_api.hpp>
#include <refrain/host/kernel_api.hpp>
#include <refrain/host/metadata_api.hpp>
#include <refrain/host/platform_api.hpp>
#include <refrain/kernel/crash.hpp>
#include <refrain/mod/discovery.hpp>
#include <refrain/mod/gamepack.hpp>
#include <refrain/mod/host.hpp>
#include <refrain/mod/install_policy.hpp>
#include <refrain/mod/rfmod.hpp>
#include <refrain/mod/startup_content.hpp>
#include <refrain/net/download.hpp>
#include <refrain/platform/process.hpp>
#include <refrain/server/content_reload_inputs.hpp>
#include <refrain/server/eula.hpp>
#include <refrain/server/game_data.hpp>
#include <refrain/server/install_layout.hpp>
#include <refrain/server/mod_lifecycle_inputs.hpp>
#include <refrain/server/server_properties.hpp>
#include <refrain/world/create.hpp>

#include <CLI/CLI.hpp>
#include <fmt/format.h>

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

constexpr refrain::log::logger log_cli{"cli"};
constexpr refrain::log::logger log_config{"config"};
constexpr refrain::log::logger log_content{"content"};
constexpr refrain::log::logger log_crash_reporter{"crash-reporter"};
constexpr refrain::log::logger log_discovery{"discovery"};
constexpr refrain::log::logger log_host{"host"};
constexpr refrain::log::logger log_logging{"logging"};
constexpr refrain::log::logger log_world{"world"};
constexpr refrain::log::logger log_mods{"mods"};
constexpr refrain::log::logger log_startup{"startup"};

} // namespace

namespace {

using refrain::app::report_error;

/// Report a startup error and return the process exit code. Logging/crash
/// reporter teardown is owned by the RAII guard in main(), so every return path
/// (including this one) runs it exactly once, in the right order.
[[nodiscard]] auto report_fatal(const refrain::error &error) -> int {
    return report_error(error);
}

/// Absolute spelling of a path for operator-facing diagnostics. Falls back to
/// the relative spelling when the operating system cannot resolve it (for
/// example because the working directory was removed), so reporting a
/// diagnostic never fails on the path itself.
[[nodiscard]] auto absolute_path(std::string_view path) -> std::string {
    std::error_code error{};
    const auto resolved{std::filesystem::absolute(
        std::filesystem::path{std::string{path}}, error)};
    return error ? std::string{path} : resolved.string();
}

/// Default `--content-composition` suffix: only `[A-Za-z0-9._-]` survive,
/// every other byte becomes '_' (P2c2; the value is used as an RFRX file
/// stem).
[[nodiscard]] auto sanitize_component(std::string_view text) -> std::string {
    std::string sanitized;
    sanitized.reserve(text.size());
    for (const char character : text) {
        const auto byte{static_cast<unsigned char>(character)};
        const bool safe{(byte >= 'A' && byte <= 'Z') ||
                        (byte >= 'a' && byte <= 'z') ||
                        (byte >= '0' && byte <= '9') || character == '.' ||
                        character == '_' || character == '-'};
        sanitized.push_back(safe ? character : '_');
    }
    if (sanitized.empty()) {
        return "unknown";
    }
    return sanitized;
}

/// `--content-gc` text -> policy (CLI11 already restricts the value; this
/// keeps the composition root fail-closed if the two ever diverge).
[[nodiscard]] auto parse_gc_mode(std::string_view text)
    -> std::optional<refrain::mod::startup_content_options::gc_mode> {
    using gc_mode = refrain::mod::startup_content_options::gc_mode;
    if (text == "off") {
        return gc_mode::off;
    }
    if (text == "dry-run") {
        return gc_mode::dry_run;
    }
    if (text == "apply") {
        return gc_mode::apply;
    }
    return std::nullopt;
}

/// Stable diagnostic name for the generated runtime error enum.
[[nodiscard]] auto
runtime_error_name(refrain::services::runtime::runtime_error error)
    -> std::string_view {
    using runtime_error = refrain::services::runtime::runtime_error;
    switch (error) {
    case runtime_error::invalid_config:
        return "invalid_config";
    case runtime_error::io_error:
        return "io_error";
    case runtime_error::internal:
        return "internal";
    }
    return "unknown";
}

/// `--content-trusted-key <id>:<hex>` (same key bytes/format as
/// `mods install --key-id/--key-hex`). The id is everything before the last
/// ':' so key ids may themselves contain ':'.
[[nodiscard]] auto
parse_content_trusted_keys(const std::vector<std::string> &specs)
    -> refrain::result<std::vector<refrain::mod::rfmod_trusted_key>> {
    std::vector<refrain::mod::rfmod_trusted_key> keys;
    keys.reserve(specs.size());
    for (const auto &spec : specs) {
        const auto separator{spec.rfind(':')};
        if (separator == std::string::npos || separator == 0U ||
            separator + 1U >= spec.size()) {
            return std::unexpected{refrain::make_error(
                refrain::error_code::invalid_argument,
                fmt::format("refrain-server: --content-trusted-key '{}' must "
                            "be <key-id>:<64-hex-public-key>",
                            spec))};
        }
        auto public_key{refrain::data::parse_public_key_hex(
            std::string_view{spec}.substr(separator + 1U))};
        if (!public_key) {
            return std::unexpected{refrain::make_error(
                refrain::error_code::invalid_argument,
                fmt::format("refrain-server: --content-trusted-key '{}': {}",
                            spec, public_key.error().message))};
        }
        keys.push_back(refrain::mod::rfmod_trusted_key{
            .key_id = spec.substr(0, separator), .public_key = *public_key});
    }
    return keys;
}

/// Does any `--mods` content store contain an installed receipt for `id`? Such
/// a mod is supplied by the operator rather than the binary, so the build-time
/// profile does not have to contain it. A directory under `mods/` is not an
/// install and therefore does not satisfy this check.
[[nodiscard]] auto
external_mod_available(const std::vector<std::string> &store_roots,
                       std::string_view id) -> bool {
    for (const auto &root : store_roots) {
        auto receipts{
            refrain::mod::list_receipt_paths_for(root, std::string{id})};
        if (!receipts) {
            continue; // an unusable root fails later with the catalog error
        }
        if (!receipts->empty()) {
            return true;
        }
    }
    return false;
}

/// Ids the binary is missing and no `--mods` store supplies.
[[nodiscard]] auto
missing_composition_mods(std::span<const std::string> ids,
                         const std::vector<std::string> &store_roots)
    -> std::vector<std::string> {
    auto missing{refrain::app::unbuilt_mod_ids(ids)};
    missing.erase(std::remove_if(missing.begin(), missing.end(),
                                 [&](const std::string &id) {
                                     return external_mod_available(store_roots,
                                                                   id);
                                 }),
                  missing.end());
    return missing;
}

/// One configuration file written on a first start.
struct default_config_file {
    std::string_view name;
    std::string_view text;
};

/// The generated configuration files. Every value is the built-in default the
/// runtime already falls back to, so writing the files changes no behaviour;
/// it makes the defaults visible, editable and documented where the operator
/// looks for them. The keys match what the runtime reads.
constexpr std::array<default_config_file, 8> k_default_config_files{{
    {.name = "refrain.toml",
     .text = "# Refrain host configuration.\n"
             "\n"
             "# Startup banner on an interactive terminal: auto, always or "
             "never.\n"
             "banner = \"auto\"\n"
             "\n"
             "## Console and file log level: trace, debug, info, warn, error "
             "or off.\n"
             "[logging]\n"
             "level = \"info\"\n"},
    {.name = "network.toml",
     .text =
         "# Refrain network configuration, named like the vanilla\n"
         "# server.properties keys it corresponds to.\n"
         "\n"
         "# Address to bind; empty binds every interface.\n"
         "bind_host = \"0.0.0.0\"\n"
         "port = 25565\n"
         "online_mode = true\n"
         "compression_threshold = 256\n"
         "view_distance = 10\n"
         "simulation_distance = 10\n"
         "\n"
         "# A connection that does not finish login within this deadline is\n"
         "# closed; the same budget applies to status and configuration.\n"
         "login_timeout_ms = 30000\n"
         "# Frame bytes one unauthenticated connection may buffer before it\n"
         "# reaches play.\n"
         "pre_play_buffer_bytes = 65536\n"
         "# Play packets and bytes one connection may queue for the tick\n"
         "# loop, and the totals across every connection.\n"
         "max_inbound_packets = 256\n"
         "max_inbound_bytes = 1048576\n"
         "max_inbound_packets_total = 8192\n"
         "max_inbound_bytes_total = 8388608\n"
         "# Play packets per second one connection may submit; 0 disables.\n"
         "rate_limit = 500\n"
         "# Teleport confirmation policy: \"vanilla\" snaps to the server\n"
         "# position and validates the reported movement; \"hardened\" keeps\n"
         "# the server position and ignores the reported position, keeping\n"
         "# only the view angle.\n"
         "teleport_confirmation = \"vanilla\"\n"
         "\n"
         "[status]\n"
         "motd = \"A Refrain Server\"\n"
         "max_players = 20\n"},
    {.name = "world.toml",
     .text = "# Refrain world configuration.\n"
             "\n"
             "# Directory the world is created in or opened from.\n"
             "path = \"world\"\n"
             "level_name = \"world\"\n"
             "allow_nether = true\n"},
    {.name = "runtime.toml",
     .text = "# Refrain tick loop configuration.\n"
             "\n"
             "# Warn when one tick stalls longer than this; 0 disables.\n"
             "watchdog_timeout_ms = 5000\n"},
    {.name = "mods.toml",
     .text = "# Refrain mod install and trust policy.\n"
             "#\n"
             "# Trust anchors are keyed by the manifest key_id and hold the\n"
             "# Ed25519 public key as 64 lowercase hex characters. Without a\n"
             "# configured anchor a signed package is never trusted, and\n"
             "# `require = true` rejects unsigned packages outright.\n"
             "\n"
             "[signature]\n"
             "require = true\n"
             "policy = \"strict\"\n"
             "\n"
             "[trust]\n"
             "\n"
             "[install]\n"
             "allow_downgrade = false\n"
             "replace_same_version = false\n"
             "keep_signer_pin = false\n"
             "\n"
             "# Explicit signer rotation allowlist:\n"
             "# [rotation.\"example.mod\"]\n"
             "# old_key_id = \"example-2025\"\n"
             "# new_key_id = \"example-2026\"\n"},
    {.name = "mods_admin.toml",
     .text =
         "# Refrain mod administration: hot lifecycle gates. The server\n"
         "# console always holds every permission.\n"
         "#\n"
         "# Who may run /mods is the 'refrain.mods.admin' permission node,\n"
         "# granted in config/permissions.toml ([ops].players for an\n"
         "# operator or a [grants] entry for one player).\n"
         "\n"
         "[lifecycle]\n"
         "# Apply an install or uninstall to the running composition.\n"
         "# Off stores the change for the next start instead. A mod that\n"
         "# cannot be replaced while the server runs refuses with the\n"
         "# reason and stays restart-required.\n"
         "hot_install = false\n"
         "# Rebuild a loaded mod as the next composition generation at\n"
         "# the next tick boundary. Off refuses the reload command.\n"
         "hot_reload = false\n"},
    {.name = "permissions.toml",
     .text =
         "# Refrain permission policy served by the built-in permission\n"
         "# service. The server console always holds every node.\n"
         "#\n"
         "# A node is a dot-separated lowercase path, for example\n"
         "# 'refrain.command.gamemode' or 'refrain.mods.admin'. A rule may\n"
         "# end in '.*' to cover a namespace and may start with '!' to\n"
         "# deny; a deny wins over a grant. Subjects are 'player:<uuid>' (a\n"
         "# profile name is accepted as a fallback), 'entity:<uuid>' and\n"
         "# 'plugin:<mod id>'; a grant may list '@<group>' to join a group\n"
         "# from [groups].\n"
         "#\n"
         "# Resolved order: console, matching deny, matching grant, an\n"
         "# operator's [op].nodes, [defaults].nodes, then\n"
         "# [defaults].default.\n"
         "\n"
         "[defaults]\n"
         "# Answer for a node no rule matched: \"deny\" or \"op\".\n"
         "# \"op\" also treats an operator as holding every node.\n"
         "default = \"deny\"\n"
         "# Nodes every subject holds. The public command surface: remove an\n"
         "# entry to hide that command from players without a grant.\n"
         "nodes = [\"refrain.command.help\", \"refrain.command.list\",\n"
         "         \"refrain.command.me\", \"refrain.command.msg\"]\n"
         "\n"
         "[op]\n"
         "# Vanilla operator ladder level that counts as an operator. It is\n"
         "# reserved for a composition that supplies a real op level in the\n"
         "# query; the built-in resolver identifies operators by "
         "[ops].players.\n"
         "min_level = 1\n"
         "# Nodes every operator holds; \"*\" is every node.\n"
         "nodes = [\"*\"]\n"
         "\n"
         "[ops]\n"
         "# Players treated as operators, by canonical lowercase profile uuid\n"
         "# or profile name. The old mods_admin.toml operator list is not\n"
         "# imported: move its entries here or into [grants].\n"
         "players = []\n"
         "\n"
         "[grants]\n"
         "\n"
         "[groups]\n"},
    {.name = "storage.toml",
     .text = "# Refrain world storage configuration.\n"
             "\n"
             "# Default zstd level for regions, and the adaptive policy by\n"
             "# distance.\n"
             "zstd_level = 3\n"
             "zstd_near_level = 1\n"
             "zstd_mid_level = 3\n"
             "zstd_far_level = 6\n"
             "zstd_near_radius = 2\n"
             "zstd_mid_radius = 8\n"
             "autosave_interval_ticks = 6000\n"
             "compact_interval_ticks = 0\n"},
}};

/// Write the default configuration files that do not exist yet. Existing files
/// are never rewritten, so an operator's edits survive an upgrade. Returns the
/// names created, in table order.
[[nodiscard]] auto write_default_config_files(std::string_view config_dir)
    -> refrain::result<std::vector<std::string>> {
    if (auto directories{refrain::core::io::create_directories(config_dir)};
        !directories) {
        return std::unexpected{directories.error()};
    }
    std::vector<std::string> created{};
    for (const auto &file : k_default_config_files) {
        const auto path{refrain::data::join_path(config_dir, file.name)};
        if (refrain::core::io::exists(path)) {
            continue;
        }
        auto written{refrain::core::io::atomic_write_text(path, file.text)};
        if (!written) {
            return std::unexpected{written.error()};
        }
        created.emplace_back(file.name);
    }
    return created;
}

/// One-screen startup summary: what this process serves and where its state
/// lives. The individual subsystems log their configuration details; this block
/// is the operator's index into them.
struct startup_summary {
    std::string world_path{};
    std::int64_t seed{0};
    bool world_created{false};
    std::string config_dir{};
    std::vector<std::string> created_config_files{};
    std::string game_data_detail{};
    std::string bind_host{};
    std::int64_t port{0};
    bool online_mode{false};
};

void log_startup_summary(const startup_summary &summary) {
    log_startup.info("{} serving Minecraft {} with data version {}",
                     refrain::version::string(),
                     refrain::server::game_data_version,
                     refrain::server::game_data_data_version);
    if (summary.world_created) {
        log_startup.info("world '{}' was created with seed {}",
                         summary.world_path, summary.seed);
    } else {
        log_startup.info("world '{}' was opened", summary.world_path);
    }
    log_startup.info("game data for Minecraft {} was {}",
                     refrain::server::game_data_version,
                     summary.game_data_detail);
    if (!summary.config_dir.empty()) {
        if (summary.created_config_files.empty()) {
            log_startup.info("configuration was read from '{}'",
                             summary.config_dir);
        } else {
            std::string names{};
            for (const auto &name : summary.created_config_files) {
                if (!names.empty()) {
                    names += ", ";
                }
                names += name;
            }
            log_startup.info("created default configuration files {} in '{}'",
                             names, summary.config_dir);
        }
    }
    log_startup.info("listening address is {}:{} with online mode {}",
                     summary.bind_host.empty() ? "0.0.0.0" : summary.bind_host,
                     summary.port, summary.online_mode ? "on" : "off");
}

} // namespace

namespace {

/// Parsed command line and validated CLI policy for one composition root.
struct cli_options {
    std::string gamepack{};
    std::string config_dir{};
    std::string log_level{};
    std::string banner_option{};
    std::string crash_dir{};
    bool dump_gamepack{};
    bool check_only{};
    std::int64_t seed_value{};
    bool seed_given{};
    std::string world_path{};
    std::string data_dir{};
    std::string server_jar{};
    bool no_data_download{};
    std::string data_manifest_url{};
    bool accept_eula{};
    std::string eula_file{};
    std::string bind_host{};
    std::int32_t bind_port{};
    std::string import_properties_path{};
    std::int64_t run_ticks{};
    std::string command_file{};
    std::string script_file{};
    std::uint64_t hash_every{};
    int world_zstd_level{};
    int zstd_near_level{};
    int zstd_mid_level{};
    int zstd_far_level{};
    std::int32_t zstd_near_radius{};
    std::int32_t zstd_mid_radius{};
    std::uint32_t watchdog_timeout_ms{};
    std::uint64_t autosave_interval_ticks{};
    std::uint64_t compact_interval_ticks{};
    std::uint64_t store_compact_interval_ticks{};
    std::uint64_t compact_min_bytes{};
    std::uint32_t compact_garbage_percent{};
    std::uint64_t content_gc_interval_ticks{};
    std::vector<std::string> required_services{};
    std::vector<std::string> mods_roots{};
    std::string mods_lock{};
    bool force_auto_scan{};
    bool no_auto_scan{};
    bool update_lock{};
    std::string content_store{};
    std::string content_inbox{};
    std::string content_composition{};
    bool force_auto_install{};
    bool no_auto_install{};
    std::string content_gc{};
    int gc_keep_days{};
    std::uint64_t gc_budget_ms{};
    int lock_timeout_ms{};
    bool content_require_signature{};
    std::vector<std::string> content_trusted_keys{};
    bool allow_downgrade{};
    bool replace_same_version{};
    bool keep_signer_pin{};
    std::string signature_policy{};
    std::vector<std::string> datapack_dirs{};
    std::vector<std::string> dev_dirs{};
    CLI::Option *seed_option{};
    CLI::Option *mods_option{};
    CLI::Option *mods_lock_option{};
    CLI::Option *update_lock_option{};
    CLI::Option *content_inbox_option{};
    CLI::Option *content_composition_option{};
    CLI::Option *auto_install_option{};
    CLI::Option *no_auto_install_option{};
    CLI::Option *content_gc_option{};
    CLI::Option *gc_keep_days_option{};
    CLI::Option *gc_budget_ms_option{};
    CLI::Option *lock_timeout_option{};
    CLI::Option *content_require_signature_option{};
    CLI::Option *content_trusted_key_option{};
    CLI::Option *allow_downgrade_option{};
    CLI::Option *replace_same_version_option{};
    CLI::Option *keep_signer_pin_option{};
    CLI::Option *signature_policy_option{};
    bool explicit_mod_inputs{};
    bool effective_auto_scan{};
    bool starts_runtime{};
    std::optional<refrain::mod::startup_content_options::gc_mode>
        content_gc_mode{};
    refrain::result<std::vector<refrain::mod::rfmod_trusted_key>>
        content_keys{};
    std::optional<refrain::mod::rfmod_signature_policy> cli_signature_policy{};
    refrain::mod::install_policy_config install_policy{};
    std::optional<refrain::server::eula_state> eula{};
    std::optional<refrain::server::install_layout> layout{};
    std::string effective_log_level{};
    std::string config_banner{};
    bool config_banner_present{};
    std::string config_banner_error{};
    refrain::log::config cfg{};
    std::string file_logging_error{};
    refrain::core::banner::mode banner_mode{};
};

/// Process-owned state, declared after the shutdown guard so destruction
/// unwinds before crash reporter and logging teardown.
struct startup_state {
    std::optional<refrain::mod::gamepack_spec> gamepack_spec{};
    std::span<const std::byte> image_bytes{};
    std::string content_composition_name{};
    std::vector<std::string_view> services{};
    std::vector<std::string> installed_stores{};
    refrain::core::config::store config_store{};
    std::string config_world_path{};
    std::string resolved_world_path{};
    std::optional<refrain::mod::composition> plan{};
    refrain::mod::host mods{};
    refrain::app::host_context host_context{mods, {}, &config_store};
    std::optional<refrain::app::composition_scope> composed{};
    std::vector<refrain::data::content_source> content_layers{};
    std::shared_ptr<const refrain::data::content_view> runtime_view{};
    std::unique_ptr<refrain::net::download_transport> downloader{};
    std::optional<refrain::server::game_data_paths> game_data{};
    std::vector<std::string> created_config_files{};
    bool world_created{};
    std::optional<refrain::services::runtime::provider> runtime{};
};

void define_cli_options([[maybe_unused]] CLI::App &app,
                        [[maybe_unused]] cli_options &o) {
    [[maybe_unused]] auto &accept_eula = o.accept_eula;
    [[maybe_unused]] auto &allow_downgrade = o.allow_downgrade;
    [[maybe_unused]] auto &allow_downgrade_option = o.allow_downgrade_option;
    [[maybe_unused]] auto &auto_install_option = o.auto_install_option;
    [[maybe_unused]] auto &autosave_interval_ticks = o.autosave_interval_ticks;
    [[maybe_unused]] auto &banner_option = o.banner_option;
    [[maybe_unused]] auto &bind_host = o.bind_host;
    [[maybe_unused]] auto &bind_port = o.bind_port;
    [[maybe_unused]] auto &check_only = o.check_only;
    [[maybe_unused]] auto &command_file = o.command_file;
    [[maybe_unused]] auto &compact_garbage_percent = o.compact_garbage_percent;
    [[maybe_unused]] auto &compact_interval_ticks = o.compact_interval_ticks;
    [[maybe_unused]] auto &compact_min_bytes = o.compact_min_bytes;
    [[maybe_unused]] auto &config_dir = o.config_dir;
    [[maybe_unused]] auto &content_composition = o.content_composition;
    [[maybe_unused]] auto &content_composition_option =
        o.content_composition_option;
    [[maybe_unused]] auto &content_gc = o.content_gc;
    [[maybe_unused]] auto &content_gc_interval_ticks =
        o.content_gc_interval_ticks;
    [[maybe_unused]] auto &content_gc_option = o.content_gc_option;
    [[maybe_unused]] auto &content_inbox = o.content_inbox;
    [[maybe_unused]] auto &content_inbox_option = o.content_inbox_option;
    [[maybe_unused]] auto &content_require_signature =
        o.content_require_signature;
    [[maybe_unused]] auto &content_require_signature_option =
        o.content_require_signature_option;
    [[maybe_unused]] auto &content_store = o.content_store;
    [[maybe_unused]] auto &content_trusted_key_option =
        o.content_trusted_key_option;
    [[maybe_unused]] auto &content_trusted_keys = o.content_trusted_keys;
    [[maybe_unused]] auto &crash_dir = o.crash_dir;
    [[maybe_unused]] auto &data_dir = o.data_dir;
    [[maybe_unused]] auto &data_manifest_url = o.data_manifest_url;
    [[maybe_unused]] auto &datapack_dirs = o.datapack_dirs;
    [[maybe_unused]] auto &dev_dirs = o.dev_dirs;
    [[maybe_unused]] auto &dump_gamepack = o.dump_gamepack;
    [[maybe_unused]] auto &eula_file = o.eula_file;
    [[maybe_unused]] auto &force_auto_install = o.force_auto_install;
    [[maybe_unused]] auto &force_auto_scan = o.force_auto_scan;
    [[maybe_unused]] auto &gamepack = o.gamepack;
    [[maybe_unused]] auto &gc_budget_ms = o.gc_budget_ms;
    [[maybe_unused]] auto &gc_budget_ms_option = o.gc_budget_ms_option;
    [[maybe_unused]] auto &gc_keep_days = o.gc_keep_days;
    [[maybe_unused]] auto &gc_keep_days_option = o.gc_keep_days_option;
    [[maybe_unused]] auto &hash_every = o.hash_every;
    [[maybe_unused]] auto &import_properties_path = o.import_properties_path;
    [[maybe_unused]] auto &keep_signer_pin = o.keep_signer_pin;
    [[maybe_unused]] auto &keep_signer_pin_option = o.keep_signer_pin_option;
    [[maybe_unused]] auto &lock_timeout_ms = o.lock_timeout_ms;
    [[maybe_unused]] auto &lock_timeout_option = o.lock_timeout_option;
    [[maybe_unused]] auto &log_level = o.log_level;
    [[maybe_unused]] auto &mods_lock = o.mods_lock;
    [[maybe_unused]] auto &mods_lock_option = o.mods_lock_option;
    [[maybe_unused]] auto &mods_option = o.mods_option;
    [[maybe_unused]] auto &mods_roots = o.mods_roots;
    [[maybe_unused]] auto &no_auto_install = o.no_auto_install;
    [[maybe_unused]] auto &no_auto_install_option = o.no_auto_install_option;
    [[maybe_unused]] auto &no_auto_scan = o.no_auto_scan;
    [[maybe_unused]] auto &no_data_download = o.no_data_download;
    [[maybe_unused]] auto &replace_same_version = o.replace_same_version;
    [[maybe_unused]] auto &replace_same_version_option =
        o.replace_same_version_option;
    [[maybe_unused]] auto &required_services = o.required_services;
    [[maybe_unused]] auto &run_ticks = o.run_ticks;
    [[maybe_unused]] auto &script_file = o.script_file;
    [[maybe_unused]] auto &seed_given = o.seed_given;
    [[maybe_unused]] auto &seed_option = o.seed_option;
    [[maybe_unused]] auto &seed_value = o.seed_value;
    [[maybe_unused]] auto &server_jar = o.server_jar;
    [[maybe_unused]] auto &signature_policy = o.signature_policy;
    [[maybe_unused]] auto &signature_policy_option = o.signature_policy_option;
    [[maybe_unused]] auto &store_compact_interval_ticks =
        o.store_compact_interval_ticks;
    [[maybe_unused]] auto &update_lock = o.update_lock;
    [[maybe_unused]] auto &update_lock_option = o.update_lock_option;
    [[maybe_unused]] auto &watchdog_timeout_ms = o.watchdog_timeout_ms;
    [[maybe_unused]] auto &world_path = o.world_path;
    [[maybe_unused]] auto &world_zstd_level = o.world_zstd_level;
    [[maybe_unused]] auto &zstd_far_level = o.zstd_far_level;
    [[maybe_unused]] auto &zstd_mid_level = o.zstd_mid_level;
    [[maybe_unused]] auto &zstd_mid_radius = o.zstd_mid_radius;
    [[maybe_unused]] auto &zstd_near_level = o.zstd_near_level;
    [[maybe_unused]] auto &zstd_near_radius = o.zstd_near_radius;
    app.add_option("-g,--gamepack", gamepack,
                   "Path to gamepack.toml (default: gamepack/gamepack.toml in "
                   "the working directory, next to the executable or in the "
                   "checkout root above it)");
    config_dir = "config";
    app.add_option("--config-dir", config_dir,
                   "Directory with per-namespace TOML configuration files, "
                   "created with the defaults on first start (disabled when "
                   "empty; default: config)");
    log_level = "info";
    app.add_option("--log-level", log_level, "Console and file log level");
    banner_option = "auto";
    app.add_option("--banner", banner_option,
                   "Startup banner policy: auto (interactive terminal only), "
                   "always or never")
        ->check(CLI::IsMember({"auto", "always", "never"}));
    // Crash reporting is on by default: the database lives in `crash/` under
    // the instance directory and the handler is discovered next to the
    // executable. `--crash-dir` overrides the location; an empty handler path
    // is resolved by the kernel from the installed layout.
    app.add_option("--crash-dir", crash_dir,
                   "Directory for the local crash database (default: crash)");
    dump_gamepack = false;
    app.add_flag("--dump-gamepack", dump_gamepack,
                 "Print the resolved gamepack/provider graph and exit");
    check_only = false;
    app.add_flag("--check", check_only,
                 "Verify the configuration, the mod composition and the lock, "
                 "then exit without creating a world or starting the tick "
                 "loop");
    seed_value = 0;
    seed_given = false;
    seed_option = app.add_option("--seed", seed_value,
                                 "World seed for a newly created world");
    seed_option->take_last();
    app.add_option("--world", world_path,
                   "RWF world directory (default: world, or world.path from "
                   "the configuration)");
    app.add_option("--data-dir", data_dir,
                   "Game data directory holding the datapack, its marker and "
                   "the structure templates (default: data; the installed "
                   "content snapshot is used when it already holds the "
                   "datapack)");
    app.add_option("--server-jar", server_jar,
                   "Your own Minecraft 26.3 server archive; when the tracked "
                   "tables and reports are missing and the source tooling is "
                   "available, the server generates them from this archive on "
                   "first start");
    no_data_download = false;
    app.add_flag("--no-data-download", no_data_download,
                 "Never fetch the official server archive; start only from a "
                 "staged or cached data directory, or generate from "
                 "--server-jar");
    data_manifest_url =
        std::string{refrain::server::default_version_manifest_url};
    app.add_option("--data-manifest-url", data_manifest_url,
                   "Version manifest used to locate the official server "
                   "archive (default: Mojang's launcher manifest)");
    accept_eula = false;
    app.add_flag("--accept-eula", accept_eula,
                 "Record acceptance of the Minecraft End User License "
                 "Agreement (https://www.minecraft.net/en-us/eula) and start");
    eula_file = "eula.toml";
    app.add_option("--eula-file", eula_file,
                   "EULA acceptance file written and read by the server "
                   "(default: eula.toml)");
    app.add_option("--bind", bind_host,
                   "Listening address override (default: bind_host from "
                   "network.toml, 0.0.0.0)");
    bind_port = -1;
    app.add_option("--port", bind_port,
                   "Listening port override (default: port from network.toml, "
                   "25565)")
        ->check(CLI::Range(0, 65535));
    app.add_option("--import-properties", import_properties_path,
                   "Import a Java server.properties file as a fallback layer");
    run_ticks = 0;
    app.add_option("--ticks", run_ticks,
                   "Run N ticks then stop (0 = until 'stop'/EOF)");
    app.add_option("--cmd-file", command_file,
                   "Batch console commands, one per line (tick 0)");
    app.add_option("--script", script_file,
                   "Tick-indexed replay script ('<tick> <command>' per line)");
    hash_every = 0;
    app.add_option("--hash-every", hash_every,
                   "Log the state hash every N ticks (0 disables)");
    world_zstd_level = 3;
    app.add_option(
        "--world-zstd-level", world_zstd_level,
        "Default zstd level for regions opened by the runtime (1..19)");
    zstd_near_level = 1;
    app.add_option("--zstd-near-level", zstd_near_level,
                   "Adaptive zstd level within the near radius (default: 1)");
    zstd_mid_level = 3;
    app.add_option("--zstd-mid-level", zstd_mid_level,
                   "Adaptive zstd level within the mid radius (default: 3)");
    zstd_far_level = 6;
    app.add_option("--zstd-far-level", zstd_far_level,
                   "Adaptive zstd level beyond the mid radius (default: 6)");
    zstd_near_radius = 2;
    app.add_option("--zstd-near-radius", zstd_near_radius,
                   "Near chunk radius for the adaptive policy (default: 2)");
    zstd_mid_radius = 8;
    app.add_option("--zstd-mid-radius", zstd_mid_radius,
                   "Mid chunk radius for the adaptive policy (default: 8)");
    watchdog_timeout_ms = 5000;
    app.add_option("--watchdog-timeout-ms", watchdog_timeout_ms,
                   "Warn when a tick is stalled longer than N ms (0 disables)");
    autosave_interval_ticks = 6000;
    app.add_option("--autosave-interval-ticks", autosave_interval_ticks,
                   "Flush dirty chunks every N ticks (0 disables)");
    compact_interval_ticks = 0;
    app.add_option("--compact-interval-ticks", compact_interval_ticks,
                   "Try runtime region compaction every N ticks (0 disables)");
    store_compact_interval_ticks = 0;
    app.add_option("--store-compact-interval-ticks",
                   store_compact_interval_ticks,
                   "Compact aux object/blob stores every N ticks (0 disables)");
    compact_min_bytes = 1ULL * 1024ULL * 1024ULL;
    app.add_option("--compact-min-bytes", compact_min_bytes,
                   "Minimum region bytes before runtime compaction "
                   "(default: 1 MiB)")
        ->check(CLI::NonNegativeNumber);
    compact_garbage_percent = 40;
    app.add_option("--compact-garbage-percent", compact_garbage_percent,
                   "Compact a region when garbage reaches this percent");
    content_gc_interval_ticks = 0;
    app.add_option(
        "--content-gc-interval-ticks", content_gc_interval_ticks,
        "Run content store mark-sweep GC every N ticks (0 disables)");
    app.add_option(
           "--require", required_services,
           "Service keys this host cannot start without (repeatable, comma "
           "separated)")
        ->delimiter(',');
    // `auto_scan` / `mods.lock` runtime wiring. `--mods` names a content
    // store root whose install receipts are the external mod catalog; a
    // `mods/<id>/` directory is never a load source.
    mods_option =
        app.add_option("--mods", mods_roots,
                       "Content store root with installed mod receipts "
                       "(repeatable; requires auto_scan)");
    mods_lock_option =
        app.add_option("--mods-lock", mods_lock,
                       "Path to mods.lock (default: <gamepack.toml "
                       "directory>/mods.lock)");
    force_auto_scan = false;
    app.add_flag("--auto-scan", force_auto_scan, "Force mod auto-discovery on");
    no_auto_scan = false;
    app.add_flag("--no-auto-scan", no_auto_scan,
                 "Force mod auto-discovery off (ignore gamepack auto_scan)");
    update_lock = false;
    update_lock_option =
        app.add_flag("--update-lock", update_lock,
                     "Rewrite an existing mods.lock when the composition "
                     "drifted (never rewritten silently)");

    // Startup content bootstrap. Every
    // option is inert unless --content-store is given, so the default startup
    // sequence is unchanged.
    app.add_option("--content-store", content_store,
                   "Content store root; enables the startup content "
                   "bootstrap (scan inbox, install, publish index, GC)");
    content_inbox_option = app.add_option("--content-inbox", content_inbox,
                                          "RFMOD inbox directory (default: "
                                          "<store>/mods/inbox)");
    content_composition_option =
        app.add_option("--content-composition", content_composition,
                       "Resolution composition to publish (default: "
                       "gamepack-<gamepack id>)");
    force_auto_install = false;
    auto_install_option =
        app.add_flag("--auto-install", force_auto_install,
                     "Install inbox packages even when discovery is disabled "
                     "(default: follow the effective auto-discovery policy)");
    no_auto_install = false;
    no_auto_install_option =
        app.add_flag("--no-auto-install", no_auto_install,
                     "Never install inbox packages (scan/report only)");
    content_gc = "apply";
    content_gc_option =
        app.add_option("--content-gc", content_gc,
                       "Startup GC policy: off, dry-run or apply")
            ->check(CLI::IsMember({"off", "dry-run", "apply"}));
    gc_keep_days = 7;
    gc_keep_days_option =
        app.add_option("--gc-keep-days", gc_keep_days,
                       "Keep unreferenced content newer than N days");
    gc_budget_ms = 2000;
    gc_budget_ms_option =
        app.add_option("--gc-budget-ms", gc_budget_ms,
                       "Wall-time budget for the startup GC deletion phase in "
                       "milliseconds; 0 = unlimited (default: 2000)")
            ->check(CLI::NonNegativeNumber);
    lock_timeout_ms = 5000;
    lock_timeout_option = app.add_option("--lock-timeout-ms", lock_timeout_ms,
                                         "Store lock timeout in milliseconds");
    content_require_signature = false;
    content_require_signature_option =
        app.add_flag("--content-require-signature", content_require_signature,
                     "Require a trusted signature for startup installs");
    content_trusted_key_option =
        app.add_option("--content-trusted-key", content_trusted_keys,
                       "Trusted signing key <id>:<hex> (repeatable)");
    allow_downgrade = false;
    allow_downgrade_option =
        app.add_flag("--allow-downgrade", allow_downgrade,
                     "Accept a mod version lower than the installed highest");
    replace_same_version = false;
    replace_same_version_option =
        app.add_flag("--replace-same-version", replace_same_version,
                     "Accept the same mod (id, version) with a different "
                     "archive digest");
    keep_signer_pin = false;
    keep_signer_pin_option =
        app.add_flag("--keep-signer-pin", keep_signer_pin,
                     "Keep a mod's signer pin after uninstalling its last "
                     "version");
    signature_policy_option =
        app.add_option("--signature-policy", signature_policy,
                       "Override the install signature policy: strict or "
                       "trusted-any")
            ->check(CLI::IsMember({"strict", "trusted-any"}));

    // Runtime content mount: external datapack directories layered on top
    // of the published content composition. Repeatable; later entries have
    // higher priority (data::vfs semantics). Independent of --content-store.
    app.add_option("--dev", dev_dirs,
                   "Loose development datapack directory (repeatable; mounted "
                   "above --datapack, never cooked)");
    app.add_option("--datapack", datapack_dirs,
                   "External datapack directory to mount at runtime "
                   "(repeatable; later entries override earlier ones)")
        ->expected(0, 16);
}

[[nodiscard]] auto parse_cli_options([[maybe_unused]] CLI::App &app,
                                     [[maybe_unused]] cli_options &o,
                                     [[maybe_unused]] int argc,
                                     [[maybe_unused]] char **argv)
    -> std::optional<int> {
    // CLI11_PARSE maps every parsing/validation error to its own exit code
    // (e.g. 105 for a validation failure). This host reserves exit 2 for usage
    // errors, so catch ParseError explicitly and normalise; --help/--version
    // (CLI::Success) keep their documented exit 0 and print as usual.
    try {
        app.parse(argc, argv);
    } catch (const CLI::Success &early_exit) {
        return app.exit(early_exit);
    } catch (const CLI::ParseError &parse_error) {
        // what() already carries the "refrain-server: " prefix.
        fmt::println(stderr, "{}", parse_error.what());
        return 2;
    }
    return std::nullopt;
}

[[nodiscard]] auto validate_cli_options([[maybe_unused]] CLI::App &app,
                                        [[maybe_unused]] cli_options &o)
    -> int {
    [[maybe_unused]] auto &allow_downgrade_option = o.allow_downgrade_option;
    [[maybe_unused]] auto &auto_install_option = o.auto_install_option;
    [[maybe_unused]] auto &cli_signature_policy = o.cli_signature_policy;
    [[maybe_unused]] auto &content_composition_option =
        o.content_composition_option;
    [[maybe_unused]] auto &content_gc = o.content_gc;
    [[maybe_unused]] auto &content_gc_mode = o.content_gc_mode;
    [[maybe_unused]] auto &content_gc_option = o.content_gc_option;
    [[maybe_unused]] auto &content_inbox_option = o.content_inbox_option;
    [[maybe_unused]] auto &content_keys = o.content_keys;
    [[maybe_unused]] auto &content_require_signature_option =
        o.content_require_signature_option;
    [[maybe_unused]] auto &content_store = o.content_store;
    [[maybe_unused]] auto &content_trusted_key_option =
        o.content_trusted_key_option;
    [[maybe_unused]] auto &content_trusted_keys = o.content_trusted_keys;
    [[maybe_unused]] auto &force_auto_install = o.force_auto_install;
    [[maybe_unused]] auto &force_auto_scan = o.force_auto_scan;
    [[maybe_unused]] auto &gc_budget_ms_option = o.gc_budget_ms_option;
    [[maybe_unused]] auto &gc_keep_days = o.gc_keep_days;
    [[maybe_unused]] auto &gc_keep_days_option = o.gc_keep_days_option;
    [[maybe_unused]] auto &keep_signer_pin_option = o.keep_signer_pin_option;
    [[maybe_unused]] auto &lock_timeout_option = o.lock_timeout_option;
    [[maybe_unused]] auto &no_auto_install = o.no_auto_install;
    [[maybe_unused]] auto &no_auto_install_option = o.no_auto_install_option;
    [[maybe_unused]] auto &no_auto_scan = o.no_auto_scan;
    [[maybe_unused]] auto &replace_same_version_option =
        o.replace_same_version_option;
    [[maybe_unused]] auto &signature_policy = o.signature_policy;
    [[maybe_unused]] auto &signature_policy_option = o.signature_policy_option;
    // The cutoff is `now - hours(24 * keep_days)`; values above the library
    // bound overflow the filesystem clock (UB) and silently disable the
    // retention window. Reject them as a usage error before anything runs.
    if (gc_keep_days < 0 || gc_keep_days > refrain::data::max_gc_keep_days) {
        fmt::println(stderr,
                     "refrain-server: --gc-keep-days must be in [0, {}]",
                     refrain::data::max_gc_keep_days);
        return 2;
    }

    if (force_auto_scan && no_auto_scan) {
        fmt::println(stderr,
                     "refrain-server: --auto-scan and --no-auto-scan are "
                     "mutually exclusive");
        return 2;
    }
    if (force_auto_install && no_auto_install) {
        fmt::println(stderr,
                     "refrain-server: --auto-install and --no-auto-install "
                     "are mutually exclusive");
        return 2;
    }
    // Silently ignoring a content option without --content-store would make
    // the operator believe the bootstrap ran; reject the combination instead
    // (same policy as --mods without auto_scan).
    const bool explicit_content_inputs{
        content_inbox_option->count() > 0 ||
        content_composition_option->count() > 0 ||
        auto_install_option->count() > 0 ||
        no_auto_install_option->count() > 0 || content_gc_option->count() > 0 ||
        gc_keep_days_option->count() > 0 || gc_budget_ms_option->count() > 0 ||
        lock_timeout_option->count() > 0 ||
        content_require_signature_option->count() > 0 ||
        content_trusted_key_option->count() > 0 ||
        allow_downgrade_option->count() > 0 ||
        replace_same_version_option->count() > 0 ||
        keep_signer_pin_option->count() > 0 ||
        signature_policy_option->count() > 0};
    if (content_store.empty() && explicit_content_inputs) {
        fmt::println(stderr, "refrain-server: --content-* / --gc-keep-days / "
                             "--gc-budget-ms / --lock-timeout-ms require "
                             "--content-store");
        return 2;
    }
    content_gc_mode = parse_gc_mode(content_gc);
    if (!content_gc_mode) {
        fmt::println(stderr,
                     "refrain-server: --content-gc must be off, dry-run or "
                     "apply");
        return 2;
    }
    content_keys = parse_content_trusted_keys(content_trusted_keys);
    if (!content_keys) {
        fmt::println(stderr, "{}", content_keys.error().message);
        return 2;
    }
    if (!signature_policy.empty()) {
        cli_signature_policy =
            refrain::mod::parse_rfmod_signature_policy(signature_policy);
        if (!cli_signature_policy) {
            fmt::println(stderr, "refrain-server: --signature-policy must be "
                                 "strict or trusted-any");
            return 2;
        }
    }
    return 0;
}

[[nodiscard]] auto load_install_policy([[maybe_unused]] CLI::App &app,
                                       [[maybe_unused]] cli_options &o) -> int {
    [[maybe_unused]] auto &allow_downgrade = o.allow_downgrade;
    [[maybe_unused]] auto &allow_downgrade_option = o.allow_downgrade_option;
    [[maybe_unused]] auto &cli_signature_policy = o.cli_signature_policy;
    [[maybe_unused]] auto &config_dir = o.config_dir;
    [[maybe_unused]] auto &content_keys = o.content_keys;
    [[maybe_unused]] auto &content_require_signature_option =
        o.content_require_signature_option;
    [[maybe_unused]] auto &content_trusted_key_option =
        o.content_trusted_key_option;
    [[maybe_unused]] auto &install_policy = o.install_policy;
    [[maybe_unused]] auto &keep_signer_pin = o.keep_signer_pin;
    [[maybe_unused]] auto &keep_signer_pin_option = o.keep_signer_pin_option;
    [[maybe_unused]] auto &replace_same_version = o.replace_same_version;
    [[maybe_unused]] auto &replace_same_version_option =
        o.replace_same_version_option;
    [[maybe_unused]] auto &signature_policy = o.signature_policy;
    // Mod install/trust policy: `config/mods.toml` is the deployment source of
    // truth; the command line overrides individual values for this one run.
    // The built-in default is the production default (require a trusted
    // signature, strict signer continuity).
    if (!config_dir.empty()) {
        const auto policy_path{
            refrain::data::join_path(config_dir, "mods.toml")};
        if (refrain::core::io::exists(policy_path)) {
            auto loaded{refrain::mod::load_install_policy(policy_path)};
            if (!loaded) {
                fmt::println(stderr, "refrain-server: {}",
                             loaded.error().message);
                return 1;
            }
            install_policy = std::move(*loaded);
        }
    }
    {
        refrain::mod::install_policy_overrides overrides{};
        if (content_require_signature_option->count() > 0) {
            overrides.require_signature = true;
        }
        if (content_trusted_key_option->count() > 0) {
            overrides.trusted_keys = std::move(*content_keys);
        }
        if (allow_downgrade_option->count() > 0) {
            overrides.allow_downgrade = true;
        }
        if (replace_same_version_option->count() > 0) {
            overrides.replace_same_version = true;
        }
        if (keep_signer_pin_option->count() > 0) {
            overrides.keep_signer_pin = true;
        }
        if (cli_signature_policy.has_value()) {
            overrides.signature_policy = *cli_signature_policy;
        }
        refrain::mod::apply_install_policy_overrides(install_policy, overrides);
    }
    return 0;
}

[[nodiscard]] auto validate_mod_cli_options([[maybe_unused]] CLI::App &app,
                                            [[maybe_unused]] cli_options &o)
    -> int {
    [[maybe_unused]] auto &dump_gamepack = o.dump_gamepack;
    [[maybe_unused]] auto &explicit_mod_inputs = o.explicit_mod_inputs;
    [[maybe_unused]] auto &mods_lock_option = o.mods_lock_option;
    [[maybe_unused]] auto &mods_option = o.mods_option;
    [[maybe_unused]] auto &update_lock_option = o.update_lock_option;
    // `--dump-gamepack` returns before the auto_scan/mods.lock stage, so mod
    // inputs would otherwise be silently ignored. Reject the combination up
    // front with the same usage-error policy as the auto_scan section below.
    explicit_mod_inputs = mods_option->count() > 0 ||
                          mods_lock_option->count() > 0 ||
                          update_lock_option->count() > 0;
    if (dump_gamepack && explicit_mod_inputs) {
        fmt::println(stderr,
                     "refrain-server: --mods/--mods-lock/--update-lock cannot "
                     "be combined with --dump-gamepack");
        return 2;
    }
    return 0;
}

[[nodiscard]] auto ensure_eula_accepted([[maybe_unused]] CLI::App &app,
                                        [[maybe_unused]] cli_options &o)
    -> int {
    [[maybe_unused]] auto &accept_eula = o.accept_eula;
    [[maybe_unused]] auto &check_only = o.check_only;
    [[maybe_unused]] auto &dump_gamepack = o.dump_gamepack;
    [[maybe_unused]] auto &eula = o.eula;
    [[maybe_unused]] auto &eula_file = o.eula_file;
    [[maybe_unused]] auto &starts_runtime = o.starts_runtime;
    // A run that only inspects the composition (`--check`, `--dump-gamepack`)
    // never creates a world or opens a port, so it does not need the EULA; a
    // run that starts the server refuses to do anything before the agreement
    // is accepted. The notice goes to stdout because logging is not running
    // yet and the operator must see it whatever the log level is.
    starts_runtime = !check_only && !dump_gamepack;
    if (starts_runtime) {
        const auto legacy{refrain::core::io::parent_directory(eula_file) +
                          "/eula.txt"};
        auto state{refrain::server::ensure_eula(refrain::server::eula_options{
            .path = eula_file, .legacy_path = legacy, .accept = accept_eula})};
        if (!state) {
            fmt::println(stderr, "refrain-server: {}", state.error().message);
            return 1;
        }
        if (!state->accepted) {
            fmt::print("{}", refrain::server::format_eula_notice(*state));
            return 1;
        }
        eula = std::move(*state);
    }
    return 0;
}

[[nodiscard]] auto discover_layout([[maybe_unused]] CLI::App &app,
                                   [[maybe_unused]] cli_options &o) -> int {
    [[maybe_unused]] auto &gamepack = o.gamepack;
    [[maybe_unused]] auto &layout = o.layout;
    // Resolve the installed layout before anything logs: the composition file
    // and the tracked game data live next to the executable in a release
    // archive and in the checkout root for a build tree, so a zero-argument
    // start does not depend on the working directory.
    auto discovered_layout{refrain::server::discover_install_layout(
        refrain::server::install_layout_options{
            .game_version = std::string{refrain::server::game_data_version},
            .gamepack = gamepack})};
    if (!discovered_layout) {
        fmt::println(stderr, "refrain-server: {}",
                     discovered_layout.error().message);
        return 1;
    }
    layout = std::move(*discovered_layout);
    if (gamepack.empty()) {
        gamepack = layout->gamepack;
    }
    return 0;
}

[[nodiscard]] auto load_logging_setup([[maybe_unused]] CLI::App &app,
                                      [[maybe_unused]] cli_options &o) -> int {
    [[maybe_unused]] auto &config_banner = o.config_banner;
    [[maybe_unused]] auto &config_banner_error = o.config_banner_error;
    [[maybe_unused]] auto &config_banner_present = o.config_banner_present;
    [[maybe_unused]] auto &config_dir = o.config_dir;
    [[maybe_unused]] auto &effective_log_level = o.effective_log_level;
    [[maybe_unused]] auto &log_level = o.log_level;
    // CLI --log-level wins; otherwise refrain.toml [logging].level is read
    // before the full store exists so early startup logs already honor it.
    effective_log_level = log_level;
    config_banner_present = false;
    if (!config_dir.empty()) {
        const auto path{std::filesystem::path{config_dir} / "refrain.toml"};
        if (std::filesystem::exists(path)) {
            auto host_config{
                refrain::core::config::document::parse_file(path.string())};
            if (!host_config) {
                fmt::println(stderr, "refrain-server: {}",
                             host_config.error().message);
                return 1;
            }
            if (app.get_option("--log-level")->count() == 0) {
                effective_log_level =
                    host_config->get_string("logging.level", log_level);
            }
            const auto parsed_banner{
                refrain::core::banner::parse_config(*host_config)};
            if (parsed_banner.status ==
                refrain::core::banner::config_status::valid) {
                config_banner = parsed_banner.text;
                config_banner_present = true;
            } else if (parsed_banner.status ==
                       refrain::core::banner::config_status::wrong_type) {
                config_banner_error = fmt::format(
                    "refrain-server: banner in '{}' must be a string: auto, "
                    "always or never",
                    path.string());
            } else if (parsed_banner.status ==
                       refrain::core::banner::config_status::invalid_value) {
                config_banner = parsed_banner.text;
                config_banner_present = true;
            }
        }
    }
    return 0;
}

[[nodiscard]] auto init_logging([[maybe_unused]] CLI::App &app,
                                [[maybe_unused]] cli_options &o) -> int {
    [[maybe_unused]] auto &cfg = o.cfg;
    [[maybe_unused]] auto &effective_log_level = o.effective_log_level;
    [[maybe_unused]] auto &file_logging_error = o.file_logging_error;
    // File logging is always on: a rotating sink writes `logs/refrain.log`
    // under the instance directory (the working directory) at the same level
    // as the console. A start where the log directory cannot be created or
    // opened degrades to console-only logging and reports why, because losing
    // diagnostics must never keep the server down.
    constexpr std::string_view default_log_path{"logs/refrain.log"};
    cfg.console_level = refrain::log::level_from_string(effective_log_level);
    cfg.file_level = cfg.console_level;
    cfg.file_path = std::string{default_log_path};
    auto logging{refrain::log::init(cfg)};
    if (!logging) {
        file_logging_error = logging.error().message;
        cfg.file_path.clear();
        cfg.file_level = refrain::log::level::off;
        logging = refrain::log::init(cfg);
        if (!logging) {
            fmt::println(stderr,
                         "refrain-server: failed to initialize logging: {}",
                         logging.error().message);
            return 1;
        }
    }
    return 0;
}

[[nodiscard]] auto resolve_banner_mode([[maybe_unused]] CLI::App &app,
                                       [[maybe_unused]] cli_options &o,
                                       [[maybe_unused]] startup_state &s)
    -> int {
    [[maybe_unused]] auto &banner_mode = o.banner_mode;
    [[maybe_unused]] auto &banner_option = o.banner_option;
    [[maybe_unused]] auto &config_banner = o.config_banner;
    [[maybe_unused]] auto &config_banner_error = o.config_banner_error;
    [[maybe_unused]] auto &config_banner_present = o.config_banner_present;
    [[maybe_unused]] auto &config_dir = o.config_dir;
    // Banner policy is CLI > refrain.toml > auto. An invalid value in the host
    // configuration fails startup instead of silently falling back to auto.
    if (!config_banner_error.empty()) {
        return report_fatal(refrain::make_error(
            refrain::error_code::invalid_argument, config_banner_error));
    }
    banner_mode = refrain::core::banner::mode::automatic;
    if (app.get_option("--banner")->count() > 0) {
        const auto parsed{refrain::core::banner::parse_mode(banner_option)};
        if (!parsed) {
            fmt::println(stderr,
                         "refrain-server: --banner must be auto, always or "
                         "never");
            return 2;
        }
        banner_mode = *parsed;
    } else if (config_banner_present) {
        const auto parsed{refrain::core::banner::parse_mode(config_banner)};
        if (!parsed) {
            return report_fatal(refrain::make_error(
                refrain::error_code::invalid_argument,
                fmt::format("refrain-server: banner in '{}' must be auto, "
                            "always or never, got '{}'",
                            (std::filesystem::path{config_dir} / "refrain.toml")
                                .string(),
                            config_banner)));
        }
        banner_mode = *parsed;
    }
    return 0;
}

void print_startup_banner([[maybe_unused]] CLI::App &app,
                          [[maybe_unused]] cli_options &o,
                          [[maybe_unused]] startup_state &s) {
    [[maybe_unused]] auto &banner_mode = o.banner_mode;
    [[maybe_unused]] auto &starts_runtime = o.starts_runtime;
    // The banner goes straight to stdout, never through the logger or file
    // sink, and only when this process is actually starting a server.
    if (starts_runtime &&
        (banner_mode == refrain::core::banner::mode::always ||
         (banner_mode == refrain::core::banner::mode::automatic &&
          refrain::platform::stdout_is_terminal()))) {
        const auto rendered{refrain::core::banner::render(
            {.terminal_width = refrain::platform::stdout_terminal_width(),
             .utf8 = refrain::platform::stdout_supports_utf8(),
             .version = refrain::version::string()})};
        if (!rendered.empty()) {
            fmt::print(stdout, "{}", rendered);
            std::fflush(stdout);
        }
    }
}

void log_startup_info([[maybe_unused]] CLI::App &app,
                      [[maybe_unused]] cli_options &o,
                      [[maybe_unused]] startup_state &s) {
    [[maybe_unused]] auto &cfg = o.cfg;
    [[maybe_unused]] auto &eula = o.eula;
    [[maybe_unused]] auto &file_logging_error = o.file_logging_error;
    [[maybe_unused]] auto &layout = o.layout;
    log_cli.info("starting {} with mod profile {} (build {})",
                 refrain::version::string(), refrain::version::mod_profile,
                 refrain::version::mod_build_id);
    if (file_logging_error.empty()) {
        log_logging.info("writing the log to '{}'",
                         absolute_path(cfg.file_path));
    } else {
        log_logging.warn("file logging is disabled: {}", file_logging_error);
    }
    if (eula) {
        if (eula->imported_legacy) {
            log_cli.info("imported the EULA acceptance from '{}'",
                         eula->legacy_path);
        } else if (eula->written) {
            log_cli.info("recorded the EULA acceptance in '{}'", eula->path);
        }
    }
    if (!layout->content_root.empty()) {
        log_content.debug("found the installed content snapshot '{}'",
                          layout->content_root);
    }
}

void init_crash_reporter([[maybe_unused]] CLI::App &app,
                         [[maybe_unused]] cli_options &o,
                         [[maybe_unused]] startup_state &s) {
    [[maybe_unused]] auto &crash_dir = o.crash_dir;
    // Crash reporting is on by default. The database lives in `crash/` under
    // the instance directory, the handler is discovered from the installed
    // layout next to the executable, and `--crash-dir` only overrides the
    // location. A failure to start the reporter is reported and never blocks
    // startup: the fallback marker and the log file remain available.
    refrain::kernel::crash_config crash{};
    crash.product = "Refrain";
    crash.version = std::string{refrain::version::release_version};
    crash.database_path = crash_dir.empty() ? std::string{"crash"} : crash_dir;
    crash.fallback_marker = true;
    crash.start_handler = true;
    crash.upload = refrain::kernel::crash_upload::disabled;
    auto crash_initialized{refrain::kernel::crash_reporter::initialize(crash)};
    if (!crash_initialized) {
        log_cli.warn("failed to start crash reporting: {}",
                     crash_initialized.error().message);
    } else {
        log_crash_reporter.info(
            "crash reporting is active with database '{}'",
            absolute_path(refrain::kernel::crash_reporter::database_path()));
    }
}

[[nodiscard]] auto load_gamepack([[maybe_unused]] CLI::App &app,
                                 [[maybe_unused]] cli_options &o,
                                 [[maybe_unused]] startup_state &s) -> int {
    [[maybe_unused]] auto &gamepack = o.gamepack;
    [[maybe_unused]] auto &gamepack_spec = s.gamepack_spec;
    [[maybe_unused]] auto &required_services = o.required_services;
    [[maybe_unused]] auto &services = s.services;
    log_host.info("loading gamepack from '{}'", gamepack);

    services.reserve(required_services.size());
    for (const auto &service : required_services) {
        services.push_back(service);
    }
    auto loaded_gamepack_spec{
        refrain::mod::load_gamepack_spec(gamepack, "server")};
    if (!loaded_gamepack_spec) {
        // report_error() goes through log::error; the shutdown guard runs
        // afterwards, so the diagnostic that explains the non-zero exit code
        // is never dropped.
        return report_error(loaded_gamepack_spec.error());
    }
    gamepack_spec = std::move(*loaded_gamepack_spec);
    return 0;
}

[[nodiscard]] auto check_auto_scan_mod_inputs([[maybe_unused]] CLI::App &app,
                                              [[maybe_unused]] cli_options &o,
                                              [[maybe_unused]] startup_state &s)
    -> int {
    [[maybe_unused]] auto &effective_auto_scan = o.effective_auto_scan;
    [[maybe_unused]] auto &explicit_mod_inputs = o.explicit_mod_inputs;
    [[maybe_unused]] auto &force_auto_scan = o.force_auto_scan;
    [[maybe_unused]] auto &gamepack_spec = s.gamepack_spec;
    [[maybe_unused]] auto &no_auto_scan = o.no_auto_scan;
    // The CLI override decides whether `--mods` is meaningful *before* any
    // scanning happens: an explicit mod input without auto_scan is a usage
    // error, not a silently ignored flag (one composition pipeline).
    effective_auto_scan =
        force_auto_scan || (gamepack_spec->auto_scan && !no_auto_scan);
    if (!effective_auto_scan && explicit_mod_inputs) {
        fmt::println(stderr, "refrain-server: --mods/--mods-lock/--update-lock "
                             "require auto_scan (enable with --auto-scan or "
                             "gamepack auto_scan = true)");
        return 2;
    }
    return 0;
}

[[nodiscard]] auto open_builtin_content([[maybe_unused]] CLI::App &app,
                                        [[maybe_unused]] cli_options &o,
                                        [[maybe_unused]] startup_state &s)
    -> int {
    [[maybe_unused]] auto &content_composition = o.content_composition;
    [[maybe_unused]] auto &content_composition_name =
        s.content_composition_name;
    [[maybe_unused]] auto &gamepack_spec = s.gamepack_spec;
    [[maybe_unused]] auto &image_bytes = s.image_bytes;
    // Verify the embedded built-in content image (manifests +
    // data of every internal mod) before it seeds the composition.
    image_bytes = std::span<const std::byte>{refrain::builtin::image_data(),
                                             refrain::builtin::image_size()};
    auto image{refrain::data::builtin_image::open(image_bytes)};
    if (!image) {
        return report_error(image.error());
    }

    log_content.info("loaded {} content files totaling {} bytes, digest {}",
                     image->file_count(), image_bytes.size(),
                     refrain::data::to_hex(image->digest()));

    // Composition name shared by the startup publish and the runtime
    // mount: explicit `--content-composition`, else the sanitized
    // gamepack-derived default.
    content_composition_name =
        content_composition.empty()
            ? "gamepack-" + sanitize_component(gamepack_spec->id)
            : content_composition;
    return 0;
}

[[nodiscard]] auto
run_startup_content_bootstrap([[maybe_unused]] CLI::App &app,
                              [[maybe_unused]] cli_options &o,
                              [[maybe_unused]] startup_state &s) -> int {
    [[maybe_unused]] auto &content_composition_name =
        s.content_composition_name;
    [[maybe_unused]] auto &content_gc_mode = o.content_gc_mode;
    [[maybe_unused]] auto &content_inbox = o.content_inbox;
    [[maybe_unused]] auto &content_store = o.content_store;
    [[maybe_unused]] auto &effective_auto_scan = o.effective_auto_scan;
    [[maybe_unused]] auto &force_auto_install = o.force_auto_install;
    [[maybe_unused]] auto &gamepack = o.gamepack;
    [[maybe_unused]] auto &gamepack_spec = s.gamepack_spec;
    [[maybe_unused]] auto &gc_budget_ms = o.gc_budget_ms;
    [[maybe_unused]] auto &gc_keep_days = o.gc_keep_days;
    [[maybe_unused]] auto &install_policy = o.install_policy;
    [[maybe_unused]] auto &lock_timeout_ms = o.lock_timeout_ms;
    [[maybe_unused]] auto &mods = s.mods;
    [[maybe_unused]] auto &mods_lock = o.mods_lock;
    [[maybe_unused]] auto &no_auto_install = o.no_auto_install;
    // Startup content bootstrap, before the mod host loads anything.
    // `--content-store` opts in; without it this stage is a no-op. The inbox
    // scan/install/index/GC order and the failure policy live in
    // mod/startup_content.hpp. This runs on the `--dump-gamepack` path too so
    // CI can smoke-test the whole pipeline without a world boot.
    if (!content_store.empty()) {
        refrain::mod::startup_content_options content{};
        content.store_root = content_store;
        content.inbox_dir = content_inbox;
        content.composition = content_composition_name;
        // Layer order is the priority list. The gamepack `[mods].list`
        // declaration order is authoritative (first entry = highest priority);
        // ids declared there without a content receipt (builtin mods) are
        // reported once and skipped by the startup index. `mods.lock` stays
        // id-sorted and its fingerprint is unchanged.
        content.base_priority = 1000;
        content.layer_order.reserve(gamepack_spec->mods.size());
        std::vector<refrain::mod::mod_ref> gamepack_pins{};
        gamepack_pins.reserve(gamepack_spec->mods.size());
        for (const auto &entry : gamepack_spec->mods) {
            content.layer_order.push_back(entry.ref.id);
            gamepack_pins.push_back(entry.ref);
        }
        // Pin baseline is mods.lock; the gamepack [mods].list is an explicit
        // override. With auto_scan disabled the lock is
        // deliberately never read: gamepack.toml is the sole source.
        std::optional<refrain::mod::mod_lock> baseline{};
        if (effective_auto_scan) {
            const auto lock_path{
                mods_lock.empty()
                    ? refrain::app::default_mods_lock_path(gamepack)
                    : mods_lock};
            if (refrain::core::io::exists(lock_path)) {
                auto stored{refrain::mod::read_mod_lock(lock_path)};
                if (!stored) {
                    return report_fatal(stored.error());
                }
                if (auto build{refrain::app::check_lock_profile(*stored)};
                    !build) {
                    return report_fatal(build.error());
                }
                baseline.emplace(std::move(*stored));
                for (const auto &pin : gamepack_pins) {
                    const auto found{std::find_if(
                        baseline->mods.begin(), baseline->mods.end(),
                        [&pin](const refrain::mod::locked_mod &entry) {
                            return entry.id == pin.id;
                        })};
                    if (found != baseline->mods.end() &&
                        found->version != pin.version) {
                        log_content.info("pinned {} from {} to {}", pin.id,
                                         found->version, pin.version);
                    }
                }
            } else {
                log_content.info(
                    "found no mods.lock, using only the gamepack pins");
            }
        }
        content.pinned_versions = refrain::mod::merge_pinned_versions(
            baseline ? &*baseline : nullptr, gamepack_pins);
        // Inbox auto-install follows the effective discovery policy: the
        // opt-out that keeps scanned mods out of the composition also keeps
        // the startup bootstrap from installing them. `--auto-install` is the
        // explicit override for a run that wants the store maintained anyway.
        content.auto_install =
            force_auto_install || (effective_auto_scan && !no_auto_install);
        content.keep_installed = true;
        content.policy = install_policy;
        content.gc = *content_gc_mode;
        content.gc_keep_days = gc_keep_days;
        content.gc_budget_ms = gc_budget_ms;
        content.lock_timeout_ms = lock_timeout_ms;
        content.log = [](std::string_view line) { log_cli.info("{}", line); };
        auto content_report{refrain::mod::run_startup_content(content)};
        if (!content_report) {
            return report_fatal(content_report.error());
        }
        log_content.info(
            "scanned {} entries, installed {}, skipped {}, failed {}, read {} "
            "receipt files and {} index entries, index is {}, deleted {} blobs "
            "and {} segments, deferred {} blobs and {} segments",
            content_report->scanned, content_report->installed,
            content_report->skipped, content_report->failed,
            content_report->receipt_files, content_report->published_entries,
            content_report->index_published ? "published" : "not published",
            content_report->gc_deleted_blobs,
            content_report->gc_deleted_segments,
            content_report->gc_deferred_blobs,
            content_report->gc_deferred_segments);
    }
    return 0;
}

[[nodiscard]] auto dump_gamepack_preview([[maybe_unused]] CLI::App &app,
                                         [[maybe_unused]] cli_options &o,
                                         [[maybe_unused]] startup_state &s)
    -> std::optional<int> {
    [[maybe_unused]] auto &dump_gamepack = o.dump_gamepack;
    [[maybe_unused]] auto &gamepack_spec = s.gamepack_spec;
    [[maybe_unused]] auto &services = s.services;
    // `--dump-gamepack` is a manifest-level inspection command: it prints the
    // gamepack's declared plan (`preview_composition`, no package reads), which
    // keeps the stable `startup-plan.txt` contract. The full catalog
    // composition above still validates the built-in image for the log line and
    // for later stages.
    if (!dump_gamepack) {
        return std::nullopt;
    }
    {
        auto preview{
            refrain::mod::preview_composition(*gamepack_spec, services)};
        if (!preview) {
            return report_error(preview.error());
        }
        std::cout << preview->format();
        return 0;
    }
}

[[nodiscard]] auto resolve_server_mod_plan([[maybe_unused]] CLI::App &app,
                                           [[maybe_unused]] cli_options &o,
                                           [[maybe_unused]] startup_state &s)
    -> int {
    [[maybe_unused]] auto &content_store = o.content_store;
    [[maybe_unused]] auto &effective_auto_scan = o.effective_auto_scan;
    [[maybe_unused]] auto &gamepack = o.gamepack;
    [[maybe_unused]] auto &gamepack_spec = s.gamepack_spec;
    [[maybe_unused]] auto &image_bytes = s.image_bytes;
    [[maybe_unused]] auto &installed_stores = s.installed_stores;
    [[maybe_unused]] auto &mods = s.mods;
    [[maybe_unused]] auto &mods_roots = o.mods_roots;
    [[maybe_unused]] auto &plan = s.plan;
    [[maybe_unused]] auto &required_services = o.required_services;
    [[maybe_unused]] auto &services = s.services;
    // External mod catalog: the content store's install receipts. `--mods`
    // names additional store roots; explicit roots must be a store directory
    // (a typo must not silently resolve to an empty catalog). The
    // `--content-store` root is always included, so mods installed by the
    // startup bootstrap above are part of the composition.
    installed_stores.reserve(mods_roots.size() + 1);
    // Preflight: a gamepack that pins a mod this binary was not built with
    // fails here with the profile diagnostic instead of surfacing later as a
    // missing service key. `--dump-gamepack` is a manifest inspection command
    // and has already returned above, so it stays usable for foreign presets.
    {
        std::vector<std::string> pinned{};
        pinned.reserve(gamepack_spec->mods.size());
        for (const auto &entry : gamepack_spec->mods) {
            pinned.push_back(entry.ref.id);
        }
        auto unbuilt{missing_composition_mods(pinned, installed_stores)};
        if (!unbuilt.empty()) {
            return report_error(refrain::make_error(
                refrain::error_code::not_found,
                refrain::app::format_unbuilt_mod_error(
                    fmt::format("gamepack '{}'", gamepack), unbuilt)));
        }
    }

    for (const auto &root : mods_roots) {
        if (!refrain::core::io::is_directory(root)) {
            fmt::println(stderr,
                         "refrain-server: mod store root '{}' is not a "
                         "directory",
                         root);
            return 2;
        }
        const auto mods_dir{refrain::data::join_path(root, "mods")};
        if (root != content_store &&
            !refrain::core::io::is_directory(mods_dir)) {
            fmt::println(stderr,
                         "refrain-server: mod store root '{}' has no 'mods' "
                         "directory",
                         root);
            return 2;
        }
        installed_stores.push_back(root);
    }
    if (!content_store.empty() &&
        std::find(installed_stores.begin(), installed_stores.end(),
                  content_store) == installed_stores.end()) {
        installed_stores.push_back(content_store);
    }
    auto resolved_plan{refrain::app::resolve_server_mods(
        *gamepack_spec, refrain::app::server_mods_options{
                            .installed_stores = installed_stores,
                            .builtin_image = image_bytes,
                            .required_services = services,
                            .auto_scan = effective_auto_scan,
                            .discovery = {.require_mods_dir = false}})};
    if (!resolved_plan) {
        return report_error(resolved_plan.error());
    }
    plan = std::move(*resolved_plan);
    plan->profile = refrain::version::mod_profile;
    plan->build_id = refrain::version::mod_build_id;
    log_host.info("resolved gamepack {} {} with ABI {}, {} mods and {} "
                  "providers",
                  plan->spec.id, plan->spec.version, plan->spec.abi,
                  plan->load_order.size(), plan->providers.size());
    for (const auto &mod : plan->load_order) {
        log_host.info("planned mod {} {}", mod.id, mod.version);
    }
    return 0;
}

[[nodiscard]] auto mount_configuration_files([[maybe_unused]] CLI::App &app,
                                             [[maybe_unused]] cli_options &o,
                                             [[maybe_unused]] startup_state &s)
    -> int {
    [[maybe_unused]] auto &config_dir = o.config_dir;
    [[maybe_unused]] auto &config_store = s.config_store;
    [[maybe_unused]] auto &mods = s.mods;
    [[maybe_unused]] auto &plan = s.plan;
    const std::filesystem::path root{config_dir};
    const auto mount_namespace = [&](std::string name,
                                     const std::filesystem::path &path) {
        if (config_dir.empty()) {
            return refrain::status_ok();
        }
        return config_store.mount(
            {.name = std::move(name), .path = path.string()});
    };
    if (auto status{mount_namespace("host", root / "refrain.toml")}; !status) {
        return report_error(status.error());
    }
    for (const auto *name :
         {"runtime", "network", "world", "storage", "permissions"}) {
        if (auto status{
                mount_namespace(name, root / (std::string{name} + ".toml"))};
            !status) {
            return report_error(status.error());
        }
    }
    for (const auto &provider : plan->providers) {
        auto id{provider.provider};
        if (const auto at{id.find('@')}; at != std::string::npos) {
            id.resize(at);
        }
        const auto path{root / "providers" / (id + ".toml")};
        std::error_code error;
        if (config_dir.empty() || !std::filesystem::exists(path, error)) {
            continue;
        }
        if (auto status{mount_namespace("provider/" + id, path)}; !status) {
            return report_error(status.error());
        }
    }
    for (const auto &selected : plan->mods) {
        const auto path{root / "mods" / (selected.id + ".toml")};
        std::error_code error;
        if (config_dir.empty() || !std::filesystem::exists(path, error)) {
            continue;
        }
        if (auto status{mount_namespace("mod/" + selected.id, path)}; !status) {
            return report_error(status.error());
        }
    }
    if (auto status{config_store.load_all()}; !status) {
        return report_error(status.error());
    }
    return 0;
}

[[nodiscard]] auto import_properties([[maybe_unused]] CLI::App &app,
                                     [[maybe_unused]] cli_options &o,
                                     [[maybe_unused]] startup_state &s) -> int {
    [[maybe_unused]] auto &config_store = s.config_store;
    [[maybe_unused]] auto &import_properties_path = o.import_properties_path;
    if (!import_properties_path.empty()) {
        auto text{refrain::core::io::read_text(
            import_properties_path,
            {.max_bytes = 1ULL * 1024ULL * 1024ULL, .allow_symlink = false})};
        if (!text) {
            return report_error(text.error());
        }
        auto imported{refrain::server::apply_server_properties(
            *text, config_store, refrain::core::config::layer::fallback,
            false)};
        if (!imported) {
            return report_error(imported.error());
        }
        for (const auto &key : imported->unknown_keys) {
            log_config.warn("ignoring unknown server.properties key '{}'", key);
        }
        log_config.info("imported {} properties from '{}'", imported->applied,
                        import_properties_path);
    }
    return 0;
}

[[nodiscard]] auto apply_cli_config_overrides([[maybe_unused]] CLI::App &app,
                                              [[maybe_unused]] cli_options &o,
                                              [[maybe_unused]] startup_state &s)
    -> int {
    [[maybe_unused]] auto &autosave_interval_ticks = o.autosave_interval_ticks;
    [[maybe_unused]] auto &bind_host = o.bind_host;
    [[maybe_unused]] auto &bind_port = o.bind_port;
    [[maybe_unused]] auto &compact_garbage_percent = o.compact_garbage_percent;
    [[maybe_unused]] auto &compact_interval_ticks = o.compact_interval_ticks;
    [[maybe_unused]] auto &compact_min_bytes = o.compact_min_bytes;
    [[maybe_unused]] auto &config_dir = o.config_dir;
    [[maybe_unused]] auto &config_store = s.config_store;
    [[maybe_unused]] auto &config_world_path = s.config_world_path;
    [[maybe_unused]] auto &store_compact_interval_ticks =
        o.store_compact_interval_ticks;
    [[maybe_unused]] auto &watchdog_timeout_ms = o.watchdog_timeout_ms;
    [[maybe_unused]] auto &world_zstd_level = o.world_zstd_level;
    [[maybe_unused]] auto &zstd_far_level = o.zstd_far_level;
    [[maybe_unused]] auto &zstd_mid_level = o.zstd_mid_level;
    [[maybe_unused]] auto &zstd_mid_radius = o.zstd_mid_radius;
    [[maybe_unused]] auto &zstd_near_level = o.zstd_near_level;
    [[maybe_unused]] auto &zstd_near_radius = o.zstd_near_radius;
    if (auto view{config_store.module("world")}) {
        config_world_path = view->get_string("path", "");
    }
    const auto override_int =
        [&](const char *option, std::string_view name_space,
            std::string_view key, std::int64_t value) -> refrain::status {
        if (app.get_option(option)->count() == 0) {
            return refrain::status_ok();
        }
        return config_store.set_int64(name_space, key, value,
                                      refrain::core::config::layer::override);
    };
    const auto apply_override = [&](const char *option,
                                    std::string_view name_space,
                                    std::string_view key, std::int64_t value) {
        if (auto status{override_int(option, name_space, key, value)};
            !status) {
            return status;
        }
        return refrain::status_ok();
    };
    if (auto status{apply_override("--world-zstd-level", "storage",
                                   "zstd_level", world_zstd_level)};
        !status) {
        return report_error(status.error());
    }
    if (auto status{apply_override("--zstd-near-level", "storage",
                                   "zstd_near_level", zstd_near_level)};
        !status) {
        return report_error(status.error());
    }
    if (auto status{apply_override("--zstd-mid-level", "storage",
                                   "zstd_mid_level", zstd_mid_level)};
        !status) {
        return report_error(status.error());
    }
    if (auto status{apply_override("--zstd-far-level", "storage",
                                   "zstd_far_level", zstd_far_level)};
        !status) {
        return report_error(status.error());
    }
    if (auto status{apply_override("--zstd-near-radius", "storage",
                                   "zstd_near_radius", zstd_near_radius)};
        !status) {
        return report_error(status.error());
    }
    if (auto status{apply_override("--zstd-mid-radius", "storage",
                                   "zstd_mid_radius", zstd_mid_radius)};
        !status) {
        return report_error(status.error());
    }
    if (auto status{apply_override("--watchdog-timeout-ms", "runtime",
                                   "watchdog_timeout_ms", watchdog_timeout_ms)};
        !status) {
        return report_error(status.error());
    }
    if (auto status{apply_override(
            "--autosave-interval-ticks", "storage", "autosave_interval_ticks",
            static_cast<std::int64_t>(autosave_interval_ticks))};
        !status) {
        return report_error(status.error());
    }
    if (auto status{apply_override(
            "--compact-interval-ticks", "storage", "compact_interval_ticks",
            static_cast<std::int64_t>(compact_interval_ticks))};
        !status) {
        return report_error(status.error());
    }
    if (auto status{apply_override(
            "--store-compact-interval-ticks", "storage",
            "store_compact_interval_ticks",
            static_cast<std::int64_t>(store_compact_interval_ticks))};
        !status) {
        return report_error(status.error());
    }
    if (auto status{apply_override(
            "--compact-min-bytes", "storage", "compact_min_bytes",
            static_cast<std::int64_t>(compact_min_bytes))};
        !status) {
        return report_error(status.error());
    }
    if (auto status{apply_override("--compact-garbage-percent", "storage",
                                   "compact_garbage_percent",
                                   compact_garbage_percent)};
        !status) {
        return report_error(status.error());
    }
    if (!bind_host.empty()) {
        if (auto status{config_store.set_string(
                "network", "bind_host", bind_host,
                refrain::core::config::layer::override)};
            !status) {
            return report_error(status.error());
        }
    }
    if (bind_port >= 0) {
        if (auto status{
                config_store.set_int64("network", "port", bind_port,
                                       refrain::core::config::layer::override)};
            !status) {
            return report_error(status.error());
        }
    }
    log_config.info("loaded {} configuration namespaces from '{}'",
                    config_store.names().size(), config_dir);
    return 0;
}

[[nodiscard]] auto enforce_distance_limits([[maybe_unused]] CLI::App &app,
                                           [[maybe_unused]] cli_options &o,
                                           [[maybe_unused]] startup_state &s)
    -> int {
    [[maybe_unused]] auto &config_store = s.config_store;
    // The distance limits are part of a contract: the network layer narrows
    // them to a byte width and the gameplay layer clamps a client request
    // between 2 and the configured value. Checking the effective values once
    // here, after the TOML, the imported properties and the CLI overrides are
    // merged, stops a bad configuration before any subsystem starts instead of
    // letting it reach that clamp. The network server repeats the check, so an
    // embedding that bypasses this host still fails closed.
    if (auto network_view{config_store.module("network")}) {
        const auto enforce_distance =
            [&network_view](std::string_view key) -> refrain::status {
            if (!network_view->contains(key)) {
                return refrain::status_ok();
            }
            constexpr std::int64_t minimum{2};
            constexpr std::int64_t maximum{32};
            const auto value{network_view->get_int64(key, minimum)};
            if (value < minimum || value > maximum) {
                return std::unexpected{refrain::make_error(
                    refrain::error_code::invalid_argument,
                    fmt::format("network.{} must be between {} and {}", key,
                                minimum, maximum))};
            }
            return refrain::status_ok();
        };
        for (const auto *key : {"view_distance", "simulation_distance"}) {
            if (auto checked{enforce_distance(key)}; !checked) {
                return report_error(checked.error());
            }
        }
    }
    return 0;
}

void resolve_world_path([[maybe_unused]] CLI::App &app,
                        [[maybe_unused]] cli_options &o,
                        [[maybe_unused]] startup_state &s) {
    [[maybe_unused]] auto &config_world_path = s.config_world_path;
    [[maybe_unused]] auto &resolved_world_path = s.resolved_world_path;
    [[maybe_unused]] auto &world_path = o.world_path;
    resolved_world_path = world_path.empty() ? config_world_path : world_path;
    if (resolved_world_path.empty()) {
        resolved_world_path = "world";
    }
    log_config.info("using world directory '{}'", resolved_world_path);
}

[[nodiscard]] auto activate_mod_host([[maybe_unused]] CLI::App &app,
                                     [[maybe_unused]] cli_options &o,
                                     [[maybe_unused]] startup_state &s) -> int {
    [[maybe_unused]] auto &config_store = s.config_store;
    [[maybe_unused]] auto &host_context = s.host_context;
    [[maybe_unused]] auto &image_bytes = s.image_bytes;
    [[maybe_unused]] auto &mods = s.mods;
    [[maybe_unused]] auto &plan = s.plan;
    [[maybe_unused]] auto &services = s.services;
    mods.set_config(config_store);
    // The host runtime API is a sealed service: register the process-owned
    // provider before any mod factory runs. Mods may query it through the
    // frozen registry, but cannot provide or replace it.
    const refrain::mod::provider_api host_core_api{
        .vtable = &refrain::host::core_vtable(),
        .self = &host_context,
        .abi_major = REFRAIN_HOST_CORE_ABI_MAJOR,
    };
    if (auto registered = mods.register_sealed_provider("refrain:host.core",
                                                        host_core_api, "1.0.0");
        !registered) {
        return report_fatal(registered.error());
    }
    const refrain::mod::provider_api host_platform_api{
        .vtable = &refrain::host::platform_vtable(),
        .self = static_cast<refrain::host::platform_context *>(&host_context),
        .abi_major = REFRAIN_HOST_PLATFORM_ABI_MAJOR,
    };
    if (auto registered = mods.register_sealed_provider(
            "refrain:host.platform", host_platform_api, "1.0.0");
        !registered) {
        return report_fatal(registered.error());
    }
    const refrain::mod::provider_api host_kernel_api{
        .vtable = &refrain::host::kernel_vtable(),
        .self = static_cast<refrain::host::kernel_context *>(&host_context),
        .abi_major = REFRAIN_HOST_KERNEL_ABI_MAJOR,
    };
    if (auto registered = mods.register_sealed_provider(
            "refrain:host.kernel", host_kernel_api, "1.0.0");
        !registered) {
        return report_fatal(registered.error());
    }
    const refrain::mod::provider_api host_metadata_api{
        .vtable = &refrain::host::metadata_vtable(),
        .self = &host_context,
        .abi_major = REFRAIN_HOST_METADATA_ABI_MAJOR,
    };
    if (auto registered = mods.register_sealed_provider(
            "refrain:host.metadata", host_metadata_api, "1.0.0");
        !registered) {
        return report_fatal(registered.error());
    }
    log_host.info("registered sealed providers refrain:host.core, "
                  "refrain:host.platform, refrain:host.kernel and "
                  "refrain:host.metadata");
    auto mods_loaded{
        refrain::app::activate_server_mods(mods, *plan, image_bytes)};
    if (!mods_loaded) {
        return report_error(mods_loaded.error());
    }
    log_host.info("loaded {} mods", mods.mods().size());
    for (const auto &mod : mods.mods()) {
        log_host.info("loaded mod {} {} with ABI {}, {}{}", mod.id, mod.version,
                      mod.abi, mod.has_code ? "code" : "data only",
                      mod.provides_summary.empty()
                          ? std::string{}
                          : ", provides " + mod.provides_summary);
    }
    s.composed.emplace(mods.services());
    auto &composed = *s.composed;
    if (auto mounted{composed.mount_external_mods(mods.mods())}; !mounted) {
        return report_fatal(mounted.error());
    }
    if (auto activated{composed.activate()}; !activated) {
        return report_fatal(activated.error());
    }
    return 0;
}

[[nodiscard]] auto build_runtime_content([[maybe_unused]] CLI::App &app,
                                         [[maybe_unused]] cli_options &o,
                                         [[maybe_unused]] startup_state &s)
    -> int {
    [[maybe_unused]] auto &content_composition_name =
        s.content_composition_name;
    [[maybe_unused]] auto &content_layers = s.content_layers;
    [[maybe_unused]] auto &content_store = o.content_store;
    [[maybe_unused]] auto &datapack_dirs = o.datapack_dirs;
    [[maybe_unused]] auto &dev_dirs = o.dev_dirs;
    [[maybe_unused]] auto &runtime_view = s.runtime_view;
    // --- runtime content mount ---------------------------------------------
    // Mount the composition published by the startup bootstrap as the
    // lowest-priority layer, then every `--datapack` directory in CLI order
    // (later = higher priority, matching data::vfs). The merged stack is
    // loaded and validated before the mod composition is resolved; malformed
    // or semantically invalid content aborts startup. The builtin RFSI image
    // is deliberately not mounted here: its paths live under `mods/<id>/...`,
    // not at a datapack root.
    if (!content_store.empty()) {
        content_layers.push_back(refrain::data::content_source{
            .kind = refrain::data::content_source_kind::composition,
            .path = content_store,
            .composition = content_composition_name,
        });
    }
    std::vector<std::string> runtime_datapacks{datapack_dirs};
    runtime_datapacks.insert(runtime_datapacks.end(), dev_dirs.begin(),
                             dev_dirs.end());
    for (const auto &datapack_dir : runtime_datapacks) {
        content_layers.push_back(refrain::data::content_source{
            .kind = refrain::data::content_source_kind::directory,
            .path = datapack_dir,
            .label = datapack_dir,
        });
    }
    auto built_view{refrain::data::content_view::build(
        content_layers,
        refrain::data::content_view_build_options{.expected_pack_format = 0,
                                                  .parse_structures = true})};
    if (!built_view) {
        return report_fatal(built_view.error());
    }
    runtime_view = std::make_shared<const refrain::data::content_view>(
        std::move(*built_view));
    constexpr std::size_t max_reported_diagnostics{5};
    const auto shown_warnings{
        std::min(runtime_view->warnings().size(), max_reported_diagnostics)};
    for (std::size_t index{0}; index < shown_warnings; ++index) {
        log_content.warn("{}", runtime_view->warnings()[index]);
    }
    if (runtime_view->warnings().size() > shown_warnings) {
        log_content.warn("{} more warnings were suppressed",
                         runtime_view->warnings().size() - shown_warnings);
    }
    if (runtime_view->empty()) {
        log_content.info("found no external content packages");
    } else {
        // The build fails closed on validation errors, so the merged view that
        // reaches this line has none; the warning count still belongs in the
        // summary an operator reads at startup.
        log_content.info(
            "loaded {} content layers and {} files with 0 errors and {} "
            "warnings",
            runtime_view->layer_count(), runtime_view->file_count(),
            runtime_view->warnings().size());
    }
    return 0;
}

[[nodiscard]] auto verify_auto_scan_lock([[maybe_unused]] CLI::App &app,
                                         [[maybe_unused]] cli_options &o,
                                         [[maybe_unused]] startup_state &s)
    -> int {
    [[maybe_unused]] auto &content_store = o.content_store;
    [[maybe_unused]] auto &effective_auto_scan = o.effective_auto_scan;
    [[maybe_unused]] auto &force_auto_scan = o.force_auto_scan;
    [[maybe_unused]] auto &gamepack = o.gamepack;
    [[maybe_unused]] auto &installed_stores = s.installed_stores;
    [[maybe_unused]] auto &mods = s.mods;
    [[maybe_unused]] auto &mods_lock = o.mods_lock;
    [[maybe_unused]] auto &plan = s.plan;
    [[maybe_unused]] auto &update_lock = o.update_lock;
    // Runtime content and the mod host are live; auto_scan/mods.lock is the
    // last optional stage, so a gamepack with auto_scan disabled returns before
    // it (the lock is only meaningful for a scanned catalog).
    if (!effective_auto_scan) {
        log_discovery.info("mod auto-discovery is disabled");
    } else {
        // --- mods.lock wiring ----------------------------------------------
        // The composition above already merged the builtin image candidates
        // with every `--mods` root through one pipeline
        // (`mod::resolve_composition`), so the resolved lock is authoritative
        // here. Drift is fatal by default (no silent composition change);
        // `--update-lock` opts into a rewrite.
        const refrain::mod::mod_lock &lock{*plan};

        // An installed mod may deliberately override a built-in one; make the
        // shadowing visible in the log but keep the resolved lock.
        for (const auto &selected : plan->load_order) {
            const auto shadows_builtin{std::any_of(
                selected.shadowed.begin(), selected.shadowed.end(),
                [](const refrain::mod::shadowed_mod &loser) {
                    return loser.origin == refrain::mod::mod_origin::builtin;
                })};
            if (!shadows_builtin) {
                continue;
            }
            log_cli.warn("mod {} from {} shadows the built-in copy",
                         selected.id, refrain::mod::to_string(selected.origin));
        }

        const auto lock_path{
            mods_lock.empty() ? refrain::app::default_mods_lock_path(gamepack)
                              : mods_lock};
        if (!refrain::core::io::exists(lock_path)) {
            auto written{refrain::mod::write_mod_lock(lock_path, lock)};
            if (!written) {
                return report_fatal(written.error());
            }
            log_mods.info("wrote lockfile {}", lock_path);
        } else {
            auto stored{refrain::mod::read_mod_lock(lock_path)};
            if (!stored) {
                return report_fatal(stored.error());
            }
            if (auto build{refrain::app::check_lock_profile(*stored)}; !build) {
                return report_fatal(build.error());
            }
            {
                std::vector<std::string> locked{};
                locked.reserve(stored->mods.size());
                for (const auto &entry : stored->mods) {
                    // Only bundled mods are the build profile's business; a
                    // user/on-disk mod in the lock lives in the instance.
                    if (entry.origin == refrain::mod::mod_origin::builtin) {
                        locked.push_back(entry.id);
                    }
                }
                auto unbuilt{
                    missing_composition_mods(locked, installed_stores)};
                if (!unbuilt.empty()) {
                    return report_fatal(refrain::make_error(
                        refrain::error_code::not_found,
                        refrain::app::format_unbuilt_mod_error(
                            fmt::format("mods.lock '{}'", lock_path),
                            unbuilt)));
                }
            }
            auto verified{
                refrain::mod::verify_mod_lock(*stored, plan->load_order)};
            const bool drifted{!verified ||
                               stored->fingerprint() != lock.fingerprint()};
            if (!drifted) {
                log_mods.info("verified lockfile {}", lock_path);
            } else if (update_lock) {
                if (!verified) {
                    log_mods.warn("failed to verify lockfile {}: {}", lock_path,
                                  verified.error().message);
                } else {
                    log_mods.warn("lockfile {} drifted from {} to {}",
                                  lock_path, stored->fingerprint(),
                                  lock.fingerprint());
                }
                auto rewritten{refrain::mod::write_mod_lock(lock_path, lock)};
                if (!rewritten) {
                    return report_fatal(rewritten.error());
                }
                log_mods.info("updated lockfile {}", lock_path);
            } else {
                // Never rewrite the lock silently: show the operator the diff
                // and the exact resolve-only command that refreshes it. The
                // same resolution runs without opening a world or a port.
                std::string refresh{
                    fmt::format("refrain-server --gamepack '{}'", gamepack)};
                if (force_auto_scan) {
                    refresh += " --auto-scan";
                }
                for (const auto &root : installed_stores) {
                    if (!content_store.empty() && root == content_store) {
                        refresh += fmt::format(" --content-store '{}'", root);
                    } else {
                        refresh += fmt::format(" --mods '{}'", root);
                    }
                }
                refresh += fmt::format(
                    " --mods-lock '{}' --update-lock --check", lock_path);
                return report_fatal(refrain::make_error(
                    refrain::error_code::version_mismatch,
                    fmt::format("mods.lock: '{}' is out of date:\n{}\nrefresh "
                                "it with: {}",
                                lock_path,
                                refrain::mod::format_lock_drift(*stored, lock),
                                refresh)));
            }
        }

        std::size_t builtin_count{0};
        std::size_t first_party_count{0};
        std::size_t user_count{0};
        for (const auto &selected : lock.mods) {
            switch (selected.origin) {
            case refrain::mod::mod_origin::builtin:
                ++builtin_count;
                break;
            case refrain::mod::mod_origin::first_party:
                ++first_party_count;
                break;
            case refrain::mod::mod_origin::user:
                ++user_count;
                break;
            }
        }
        log_mods.info("resolved {} mods, {} builtin, {} first-party and {} "
                      "user",
                      lock.mods.size(), builtin_count, first_party_count,
                      user_count);
        log_cli.info("{}", refrain::mod::format_mod_lock(lock));
    }
    return 0;
}

[[nodiscard]] auto ensure_game_data([[maybe_unused]] CLI::App &app,
                                    [[maybe_unused]] cli_options &o,
                                    [[maybe_unused]] startup_state &s) -> int {
    [[maybe_unused]] auto &data_dir = o.data_dir;
    [[maybe_unused]] auto &data_manifest_url = o.data_manifest_url;
    [[maybe_unused]] auto &downloader = s.downloader;
    [[maybe_unused]] auto &game_data = s.game_data;
    [[maybe_unused]] auto &layout = o.layout;
    [[maybe_unused]] auto &no_data_download = o.no_data_download;
    [[maybe_unused]] auto &server_jar = o.server_jar;
    // --- first-run game data ------------------------------------------------
    // The datapack is not shipped with the server: after the EULA is accepted
    // the first start fetches the official server archive from Mojang, checks
    // it against the published SHA-1 and keeps only the unpacked datapack and
    // structure templates. Later starts reuse the data directory without
    // touching the network. `--no-data-download` forbids the fetch entirely,
    // for offline hosts and pre-staged installs. When the install ships no
    // content snapshot and the operator does not stage the tracked tables and
    // reports, the generation entry point of a source checkout regenerates them
    // from the operator's own archive; a new world otherwise fails here with
    // one message instead of failing halfway through generation.
    if (!no_data_download) {
        auto transport{refrain::net::make_curl_download_transport()};
        if (transport) {
            downloader = std::move(*transport);
        } else {
            log_cli.warn("HTTPS downloads are unavailable: {}",
                         transport.error().message);
        }
    }
    auto resolved_game_data{refrain::server::ensure_game_data(
        refrain::server::game_data_options{
            .data_dir = data_dir,
            .installed_content_root = layout->content_root,
            .download_allowed = !no_data_download,
            .manifest_url = data_manifest_url,
            .working_directory = {},
            .generation =
                refrain::server::game_data_generation_options{
                    .script = layout->generation_script,
                    .server_jar = server_jar,
                    .tools = layout->tools_program},
            // A world that generates chunks and serves clients cannot run
            // without the tracked data; refuse before opening or creating one.
            .require_tracked_artifacts = true},
        downloader.get())};
    if (!resolved_game_data) {
        return report_fatal(resolved_game_data.error());
    }
    game_data = std::move(*resolved_game_data);
    return 0;
}

[[nodiscard]] auto write_default_configs([[maybe_unused]] CLI::App &app,
                                         [[maybe_unused]] cli_options &o,
                                         [[maybe_unused]] startup_state &s)
    -> int {
    [[maybe_unused]] auto &config_dir = o.config_dir;
    [[maybe_unused]] auto &created_config_files = s.created_config_files;
    [[maybe_unused]] auto &import_properties_path = o.import_properties_path;
    // The generated configuration files make every default visible and
    // editable. They are written after the `--check` exit so inspection runs
    // leave the filesystem untouched; this run already uses the same values as
    // code defaults. `--import-properties` keeps them unwritten: the import is
    // a fallback layer below the operator's TOML files, and creating files with
    // the defaults above it would silently shadow the imported values.
    if (!config_dir.empty() && import_properties_path.empty()) {
        auto created{write_default_config_files(config_dir)};
        if (!created) {
            return report_fatal(created.error());
        }
        created_config_files = std::move(*created);
    }
    return 0;
}

[[nodiscard]] auto create_world_if_needed([[maybe_unused]] CLI::App &app,
                                          [[maybe_unused]] cli_options &o,
                                          [[maybe_unused]] startup_state &s)
    -> int {
    [[maybe_unused]] auto &resolved_world_path = s.resolved_world_path;
    [[maybe_unused]] auto &seed_given = o.seed_given;
    [[maybe_unused]] auto &seed_option = o.seed_option;
    [[maybe_unused]] auto &seed_value = o.seed_value;
    [[maybe_unused]] auto &world_created = s.world_created;
    // From here on the process owns a world: create it when the directory does
    // not hold one yet, then hand it to the runtime provider.
    world_created = false;
    if (!refrain::core::io::exists(resolved_world_path + "/meta.rfw")) {
        seed_given = seed_option->count() > 0;
        if (!seed_given) {
            seed_value =
                static_cast<std::int64_t>(std::random_device{}() & 0x7FFFFFFFU);
        }
        auto created{refrain::world::create_world(resolved_world_path,
                                                  seed_value, "world")};
        if (!created) {
            return report_fatal(created.error());
        }
        world_created = true;
        log_world.info("created world at '{}' with seed {}",
                       resolved_world_path, seed_value);
    }
    return 0;
}

[[nodiscard]] auto resolve_runtime_provider([[maybe_unused]] CLI::App &app,
                                            [[maybe_unused]] cli_options &o,
                                            [[maybe_unused]] startup_state &s)
    -> int {
    [[maybe_unused]] auto &mods = s.mods;
    [[maybe_unused]] auto &runtime = s.runtime;
    [[maybe_unused]] auto &services = s.services;
    const auto runtime_provider{
        mods.services().active_provider("refrain:runtime")};
    if (!runtime_provider) {
        return report_fatal(refrain::make_error(
            refrain::error_code::not_found,
            "refrain-server: --world requires an active 'refrain:runtime' "
            "provider; the gamepack did not select one"));
    }
    const auto *runtime_api{static_cast<const refrain::mod::provider_api *>(
        runtime_provider->instance)};
    if (runtime_api == nullptr || runtime_api->vtable == nullptr) {
        return report_fatal(refrain::make_error(
            refrain::error_code::mod_error,
            "refrain-server: 'refrain:runtime' provider has no ABI vtable"));
    }
    s.runtime.emplace(*static_cast<const refrain_services_runtime_vtable *>(
                          runtime_api->vtable),
                      runtime_api->self);
    return 0;
}

void publish_runtime_inputs([[maybe_unused]] CLI::App &app,
                            [[maybe_unused]] cli_options &o,
                            [[maybe_unused]] startup_state &s) {
    [[maybe_unused]] auto &content_layers = s.content_layers;
    [[maybe_unused]] auto &effective_auto_scan = o.effective_auto_scan;
    [[maybe_unused]] auto &game_data = s.game_data;
    [[maybe_unused]] auto &installed_stores = s.installed_stores;
    [[maybe_unused]] auto &runtime_view = s.runtime_view;
    // The frozen `refrain:runtime` contract has no game-data fields. The
    // first-party runtime provider runs in this process, so the resolved paths
    // are published for it here; an embedding that never publishes keeps the
    // runtime's checkout defaults.
    refrain::server::publish_game_data_paths(*game_data);
    // A staged hot change re-resolves the installed catalog, so the runtime
    // must use the same roots and effective auto-scan policy this composition
    // was resolved with. The contract carries only the content store path
    // (the periodic GC target); the rest is handed over the same way.
    refrain::server::publish_mod_lifecycle_inputs(
        refrain::server::mod_lifecycle_inputs{
            .store_roots = installed_stores,
            .auto_scan = effective_auto_scan,
        });
    // The content view the server starts with and the re-openable layer list it
    // was built from. The runtime rebuilds the same stack for a hot content
    // reload and publishes each committed view for the tick.
    refrain::server::publish_content_reload_inputs(
        refrain::server::content_reload_inputs{
            .sources = content_layers,
            .initial = runtime_view,
        });
}

void assemble_and_log_startup_summary([[maybe_unused]] CLI::App &app,
                                      [[maybe_unused]] cli_options &o,
                                      [[maybe_unused]] startup_state &s) {
    [[maybe_unused]] auto &bind_host = o.bind_host;
    [[maybe_unused]] auto &config_dir = o.config_dir;
    [[maybe_unused]] auto &config_store = s.config_store;
    [[maybe_unused]] auto &created_config_files = s.created_config_files;
    [[maybe_unused]] auto &game_data = s.game_data;
    [[maybe_unused]] auto &resolved_world_path = s.resolved_world_path;
    [[maybe_unused]] auto &seed_value = o.seed_value;
    [[maybe_unused]] auto &world_created = s.world_created;
    [[maybe_unused]] auto &world_path = o.world_path;
    // Effective network values for the startup summary: the same views the
    // runtime reads, after the CLI overrides installed above.
    startup_summary summary{};
    summary.world_path = resolved_world_path;
    summary.world_created = world_created;
    summary.seed = world_created ? seed_value : 0;
    summary.config_dir = config_dir;
    summary.created_config_files = created_config_files;
    summary.game_data_detail = game_data->detail;
    if (auto network_view{config_store.module("network")}) {
        summary.bind_host = network_view->get_string("bind_host", "0.0.0.0");
        summary.port = network_view->get_int64("port", 25565);
        summary.online_mode = network_view->get_bool("online_mode", true);
    } else {
        summary.bind_host = "0.0.0.0";
        summary.port = 25565;
        summary.online_mode = true;
    }
    log_startup_summary(summary);
}

[[nodiscard]] auto build_runtime_config([[maybe_unused]] CLI::App &app,
                                        [[maybe_unused]] cli_options &o,
                                        [[maybe_unused]] startup_state &s)
    -> refrain::services::runtime::runtime_config {
    [[maybe_unused]] auto &autosave_interval_ticks = o.autosave_interval_ticks;
    [[maybe_unused]] auto &command_file = o.command_file;
    [[maybe_unused]] auto &compact_garbage_percent = o.compact_garbage_percent;
    [[maybe_unused]] auto &compact_interval_ticks = o.compact_interval_ticks;
    [[maybe_unused]] auto &compact_min_bytes = o.compact_min_bytes;
    [[maybe_unused]] auto &config_dir = o.config_dir;
    [[maybe_unused]] auto &content_gc_interval_ticks =
        o.content_gc_interval_ticks;
    [[maybe_unused]] auto &content_gc_mode = o.content_gc_mode;
    [[maybe_unused]] auto &content_store = o.content_store;
    [[maybe_unused]] auto &gc_budget_ms = o.gc_budget_ms;
    [[maybe_unused]] auto &gc_keep_days = o.gc_keep_days;
    [[maybe_unused]] auto &hash_every = o.hash_every;
    [[maybe_unused]] auto &resolved_world_path = s.resolved_world_path;
    [[maybe_unused]] auto &run_ticks = o.run_ticks;
    [[maybe_unused]] auto &runtime = s.runtime;
    [[maybe_unused]] auto &script_file = o.script_file;
    [[maybe_unused]] auto &services = s.services;
    [[maybe_unused]] auto &store_compact_interval_ticks =
        o.store_compact_interval_ticks;
    [[maybe_unused]] auto &watchdog_timeout_ms = o.watchdog_timeout_ms;
    [[maybe_unused]] auto &world_path = o.world_path;
    [[maybe_unused]] auto &world_zstd_level = o.world_zstd_level;
    [[maybe_unused]] auto &zstd_far_level = o.zstd_far_level;
    [[maybe_unused]] auto &zstd_mid_level = o.zstd_mid_level;
    [[maybe_unused]] auto &zstd_mid_radius = o.zstd_mid_radius;
    [[maybe_unused]] auto &zstd_near_level = o.zstd_near_level;
    [[maybe_unused]] auto &zstd_near_radius = o.zstd_near_radius;
    // Pure data assembly: every string is borrowed from the CLI locals above
    // and stays alive for the whole `run` call.
    auto runtime_config{refrain::services::runtime::make_runtime_config()};
    runtime_config.world_path =
        refrain::contracts::to_borrowed(std::string_view{resolved_world_path});
    runtime_config.ticks = run_ticks;
    runtime_config.command_file =
        refrain::contracts::to_borrowed(std::string_view{command_file});
    runtime_config.script_file =
        refrain::contracts::to_borrowed(std::string_view{script_file});
    runtime_config.hash_every = hash_every;
    runtime_config.world_zstd_level = world_zstd_level;
    runtime_config.zstd_near_level = zstd_near_level;
    runtime_config.zstd_mid_level = zstd_mid_level;
    runtime_config.zstd_far_level = zstd_far_level;
    runtime_config.zstd_near_radius = zstd_near_radius;
    runtime_config.zstd_mid_radius = zstd_mid_radius;
    runtime_config.watchdog_timeout_ms = watchdog_timeout_ms;
    runtime_config.autosave_interval_ticks = autosave_interval_ticks;
    runtime_config.compact_interval_ticks = compact_interval_ticks;
    runtime_config.compact_min_bytes = compact_min_bytes;
    runtime_config.compact_garbage_percent = compact_garbage_percent;
    runtime_config.store_compact_interval_ticks = store_compact_interval_ticks;
    runtime_config.content_store =
        refrain::contracts::to_borrowed(std::string_view{content_store});
    runtime_config.content_gc_apply =
        content_gc_mode ==
        refrain::mod::startup_content_options::gc_mode::apply;
    runtime_config.content_gc_keep_days = gc_keep_days;
    runtime_config.content_gc_budget_ms = gc_budget_ms;
    runtime_config.content_gc_interval_ticks =
        content_gc_mode == refrain::mod::startup_content_options::gc_mode::off
            ? 0
            : content_gc_interval_ticks;
    // The runtime reads the mod management policy and the hot lifecycle gates
    // from the host configuration directory; the directory itself stays
    // host-owned and is only borrowed for the duration of `run`.
    runtime_config.config_dir =
        refrain::contracts::to_borrowed(std::string_view{config_dir});
    return runtime_config;
}

[[nodiscard]] auto run_runtime_provider(
    [[maybe_unused]] CLI::App &app, [[maybe_unused]] cli_options &o,
    [[maybe_unused]] startup_state &s,
    const refrain::services::runtime::runtime_config &runtime_config) -> int {
    [[maybe_unused]] auto &runtime = s.runtime;
    auto exit_code{s.runtime->run(runtime_config)};
    if (!exit_code) {
        return report_fatal(refrain::make_error(
            refrain::error_code::mod_error,
            fmt::format("refrain-server: 'refrain:runtime' provider failed: {}",
                        runtime_error_name(exit_code.error()))));
    }
    return *exit_code;
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    CLI::App app{"Refrain dedicated server (server-first)", "refrain-server"};
    app.set_version_flag("--version", std::string{refrain::version::string()});
    app.footer(
        "Defaults: world './world', configuration './config', game data "
        "'./data', listening address '0.0.0.0:25565', online mode on, view "
        "distance 10 and 20 players. Every default is printed at startup and "
        "can be overridden by the matching flag or TOML file.\n"
        "\n"
        "First run: without an accepted EULA the server writes './eula.toml' "
        "with eula = false, prints the EULA notice and exits without creating "
        "a world or opening a port. Read https://www.minecraft.net/en-us/eula "
        "and run 'refrain-server --accept-eula'. The server then downloads the "
        "official Minecraft " +
        std::string{refrain::server::game_data_version} +
        " server archive from Mojang's version manifest, verifies its "
        "SHA-1 and unpacks the datapack and structure templates into "
        "'./data'. Later starts reuse that cache; '--no-data-download' "
        "makes the server offline-only.\n"
        "\n"
        "The default composition is 'gamepack/gamepack.toml' in the "
        "working directory, next to the executable or in the checkout "
        "root above it; the installed content snapshot is "
        "'content/vanilla/" +
        std::string{refrain::server::game_data_version} + "'.");
    cli_options o{};

    define_cli_options(app, o);
    if (auto early{parse_cli_options(app, o, argc, argv)}; early) {
        return *early;
    }
    if (auto code{validate_cli_options(app, o)}; code != 0) {
        return code;
    }
    if (auto code{load_install_policy(app, o)}; code != 0) {
        return code;
    }
    if (auto code{validate_mod_cli_options(app, o)}; code != 0) {
        return code;
    }
    if (auto code{ensure_eula_accepted(app, o)}; code != 0) {
        return code;
    }
    if (auto code{discover_layout(app, o)}; code != 0) {
        return code;
    }
    if (auto code{load_logging_setup(app, o)}; code != 0) {
        return code;
    }
    if (auto code{init_logging(app, o)}; code != 0) {
        return code;
    }
    // The server tick thread is the process main thread; the
    // name is what `[main/info]` and `top -H` display.
    refrain::log::set_thread_name("main");

    // The composition root owns teardown on every return path below: detach the
    // crash reporter first (its shutdown diagnostics go through log) and only
    // then tear logging down. The guard is declared once logging is up, so all
    // returns after this point share the same cleanup.
    struct shutdown_guard {
        ~shutdown_guard() {
            refrain::kernel::crash_reporter::shutdown();
            refrain::log::shutdown();
        }
    } shutdown_guard_instance{};
    startup_state s{};
    if (auto code{resolve_banner_mode(app, o, s)}; code != 0) {
        return code;
    }
    print_startup_banner(app, o, s);
    log_startup_info(app, o, s);
    init_crash_reporter(app, o, s);
    if (auto code{load_gamepack(app, o, s)}; code != 0) {
        return code;
    }
    if (auto code{check_auto_scan_mod_inputs(app, o, s)}; code != 0) {
        return code;
    }
    if (auto code{open_builtin_content(app, o, s)}; code != 0) {
        return code;
    }
    if (auto code{run_startup_content_bootstrap(app, o, s)}; code != 0) {
        return code;
    }
    if (auto early{dump_gamepack_preview(app, o, s)}; early) {
        return *early;
    }
    if (auto code{resolve_server_mod_plan(app, o, s)}; code != 0) {
        return code;
    }
    if (auto code{mount_configuration_files(app, o, s)}; code != 0) {
        return code;
    }
    if (auto code{import_properties(app, o, s)}; code != 0) {
        return code;
    }
    if (auto code{apply_cli_config_overrides(app, o, s)}; code != 0) {
        return code;
    }
    if (auto code{enforce_distance_limits(app, o, s)}; code != 0) {
        return code;
    }
    resolve_world_path(app, o, s);
    if (auto code{activate_mod_host(app, o, s)}; code != 0) {
        return code;
    }
    if (auto code{build_runtime_content(app, o, s)}; code != 0) {
        return code;
    }
    if (auto code{verify_auto_scan_lock(app, o, s)}; code != 0) {
        return code;
    }
    // A composition-only run stops here. `--check` and `--dump-gamepack` ask
    // what would start, not to start it, so they leave the filesystem alone.
    if (o.check_only) {
        return 0;
    }
    if (auto code{ensure_game_data(app, o, s)}; code != 0) {
        return code;
    }
    if (auto code{write_default_configs(app, o, s)}; code != 0) {
        return code;
    }
    if (auto code{create_world_if_needed(app, o, s)}; code != 0) {
        return code;
    }
    if (auto code{resolve_runtime_provider(app, o, s)}; code != 0) {
        return code;
    }
    publish_runtime_inputs(app, o, s);
    assemble_and_log_startup_summary(app, o, s);
    auto runtime_config{build_runtime_config(app, o, s)};
    return run_runtime_provider(app, o, s, runtime_config);
}
