// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// CLI-level parity between `refrain-tools mods lock` and `refrain-server`:
// usage errors on contradictory and opt-out mod inputs, the startup inbox
// coupling to auto-discovery, and byte-identical locks for the same options.

#include <refrain/core/io.hpp>
#include <refrain/data/checksum.hpp>
#include <refrain/data/signature.hpp>
#include <refrain/mod/rfmod.hpp>
#include <refrain/platform/process.hpp>
#include <refrain/platform/subprocess.hpp>

#include "support/scratch_directory.hpp"

#include <boost/ut.hpp>

#include <fmt/format.h>

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace boost::ut;

namespace fs = std::filesystem;
namespace data = refrain::data;
namespace io = refrain::core::io;
namespace mod = refrain::mod;
namespace test_support = refrain::test_support;

constexpr std::string_view ci_seed_hex{
    "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f"};
constexpr std::string_view ci_key_id{"ci-test"};

[[nodiscard]] auto source_path(std::string_view relative) -> std::string {
    return std::string{REFRAIN_SOURCE_DIR} + "/" + std::string{relative};
}

/// The CLI runner below uses a POSIX shell to split stdout and stderr, so the
/// suite skips on Windows where the executable suffix marks that backend.
[[nodiscard]] auto on_windows() -> bool {
    const auto executable{refrain::platform::executable_path()};
    if (!executable) {
        return false;
    }
    return executable->size() >= 4 &&
           (executable->ends_with(".exe") || executable->ends_with(".EXE"));
}

/// Sibling binaries and the generated builtin image live next to the running
/// test binary in whichever build directory produced it.
[[nodiscard]] auto build_root() -> std::optional<fs::path> {
    const auto executable{refrain::platform::executable_path()};
    expect(executable.has_value()) << "cannot locate the test executable";
    if (!executable) {
        return std::nullopt;
    }
    const fs::path path{std::string{*executable}};
    return path.parent_path().parent_path();
}

[[nodiscard]] auto binary_path(std::string_view name)
    -> std::optional<std::string> {
    const auto root{build_root()};
    if (!root) {
        return std::nullopt;
    }
    const auto suffix{on_windows() ? ".exe" : ""};
    return (*root / "bin" / (std::string{name} + suffix)).string();
}

[[nodiscard]] auto builtin_image_path() -> std::optional<std::string> {
    const auto root{build_root()};
    if (!root) {
        return std::nullopt;
    }
    return (*root / "generated" / "builtin.image").string();
}

[[nodiscard]] auto shell_quote(std::string_view value) -> std::string {
    std::string out{"'"};
    for (const char character : value) {
        if (character == '\'') {
            out += "'\\''";
        } else {
            out += character;
        }
    }
    out += '\'';
    return out;
}

struct cli_output {
    int exit_code{-1};
    std::string out{};
    std::string err{};

    [[nodiscard]] auto combined() const -> std::string { return out + err; }
};

[[nodiscard]] auto run_cli(std::string_view program,
                           const std::vector<std::string> &arguments,
                           const fs::path &scratch)
    -> std::optional<cli_output> {
    const auto stdout_path{scratch / "cli-stdout.txt"};
    const auto stderr_path{scratch / "cli-stderr.txt"};
    std::error_code error;
    fs::remove(stdout_path, error);
    fs::remove(stderr_path, error);

    const auto program_path{binary_path(program)};
    expect(program_path.has_value());
    if (!program_path) {
        return std::nullopt;
    }
    std::string command{shell_quote(*program_path)};
    for (const auto &argument : arguments) {
        command += " ";
        command += shell_quote(argument);
    }
    command += fmt::format(" >{} 2>{}", shell_quote(stdout_path.string()),
                           shell_quote(stderr_path.string()));
    auto result{
        refrain::platform::run_process({.program = "/bin/sh",
                                        .arguments = {"-c", command},
                                        .timeout = std::chrono::seconds{120}})};
    expect(static_cast<bool>(result)) << "cannot run the CLI subprocess";
    if (!result) {
        return std::nullopt;
    }
    expect(!result->timed_out) << "CLI subprocess timed out";
    if (result->timed_out) {
        return std::nullopt;
    }
    auto out{io::read_text(stdout_path.string())};
    auto err{io::read_text(stderr_path.string())};
    expect(out.has_value() && err.has_value());
    if (!out || !err) {
        return std::nullopt;
    }
    return cli_output{.exit_code = result->exit_code,
                      .out = std::move(*out),
                      .err = std::move(*err)};
}

/// Pack the checked-in synthetic signed fixture with the deterministic CI key.
[[nodiscard]] auto pack_signed_fixture(const fs::path &archive_path,
                                       std::string &public_key_hex)
    -> refrain::result<data::ml_dsa_65_keypair> {
    auto seed{data::parse_seed_hex(ci_seed_hex)};
    expect(static_cast<bool>(seed));
    auto keypair{data::keypair_from_seed(*seed)};
    expect(static_cast<bool>(keypair));
    if (!keypair) {
        return std::unexpected{keypair.error()};
    }
    public_key_hex = data::to_hex(keypair->public_key);
    mod::rfmod_write_options write_options{};
    write_options.signing = mod::rfmod_signing_options{
        .secret_key = keypair->secret_key, .key_id = std::string{ci_key_id}};
    auto packed{mod::pack_mod_directory(source_path("test/fixtures/mod-rfmod"),
                                        archive_path.string(), write_options)};
    expect(static_cast<bool>(packed)) << "pack_mod_directory failed";
    if (!packed) {
        return std::unexpected{packed.error()};
    }
    return keypair;
}

} // namespace

const suite mods_lock_cli_tests = [] {
    "tools CLI: contradictory scan overrides exit 2"_test = [] {
        if (on_windows()) {
            return;
        }
        test_support::scratch_directory scratch{};
        auto result{run_cli("refrain-tools",
                            {"mods", "lock", "-g",
                             source_path("gamepack/gamepack.toml"),
                             "--auto-scan", "--no-auto-scan"},
                            scratch.path())};
        expect(result.has_value());
        if (!result) {
            return;
        }
        expect(result->exit_code == 2);
        expect(result->err.find("mutually exclusive") != std::string::npos);
    };

    "tools CLI: explicit mod inputs under the opt-out exit 2"_test = [] {
        if (on_windows()) {
            return;
        }
        test_support::scratch_directory scratch{};
        const auto gamepack{source_path("gamepack/gamepack.toml")};
        const auto store{scratch.path() / "store"};
        std::error_code error;
        expect(fs::create_directories(store / "mods", error));
        expect(!error);

        const std::vector<std::vector<std::string>> cases{
            {"mods", "lock", "-g", gamepack, "--no-auto-scan", "--mods",
             store.string()},
            {"mods", "lock", "-g", gamepack, "--no-auto-scan", "--lock",
             (scratch.path() / "opt-out.lock").string()},
            {"mods", "lock", "-g", gamepack, "--no-auto-scan", "--write"},
        };
        for (const auto &arguments : cases) {
            auto result{run_cli("refrain-tools", arguments, scratch.path())};
            expect(result.has_value());
            if (!result) {
                continue;
            }
            expect(result->exit_code == 2);
            expect(result->err.find("require auto_scan") != std::string::npos);
        }
        expect(!fs::exists(scratch.path() / "opt-out.lock"));
    };

    "tools CLI: disabled gamepack rejects explicit mod inputs"_test = [] {
        if (on_windows()) {
            return;
        }
        test_support::scratch_directory scratch{};
        const auto store{scratch.path() / "store"};
        std::error_code error;
        expect(fs::create_directories(store / "mods", error));
        expect(!error);
        auto text{io::read_text(source_path("gamepack/gamepack.toml"))};
        expect(text.has_value());
        if (!text) {
            return;
        }
        constexpr std::string_view scan_on{"auto_scan = true"};
        const auto at{text->find(scan_on)};
        expect(at != std::string::npos);
        if (at == std::string::npos) {
            return;
        }
        text->replace(at, scan_on.size(), "auto_scan = false");
        const auto gamepack{scratch.path() / "pinned-gamepack.toml"};
        expect(io::write_text(gamepack.string(), *text).has_value());

        // Without --no-auto-scan the gamepack policy itself disables
        // discovery, so explicit mod inputs remain usage errors.
        auto tools{run_cli(
            "refrain-tools",
            {"mods", "lock", "-g", gamepack.string(), "--mods", store.string()},
            scratch.path())};
        expect(tools.has_value() && tools->exit_code == 2);
        if (tools) {
            expect(tools->err.find("require auto_scan") != std::string::npos);
        }
        auto server{run_cli("refrain-server",
                            {"--gamepack", gamepack.string(), "--mods",
                             store.string(), "--check"},
                            scratch.path())};
        expect(server.has_value() && server->exit_code == 2);
        if (server) {
            expect(server->err.find("require auto_scan") != std::string::npos);
        }
        auto combined{run_cli("refrain-tools",
                              {"mods", "lock", "-g", gamepack.string(),
                               "--no-auto-scan", "--mods", store.string()},
                              scratch.path())};
        expect(combined.has_value() && combined->exit_code == 2);
        if (combined) {
            expect(combined->err.find("require auto_scan") !=
                   std::string::npos);
        }
    };

    "tools CLI: an unreadable gamepack reports its error before the opt-out "
    "check"_test = [] {
        if (on_windows()) {
            return;
        }
        test_support::scratch_directory scratch{};
        const auto store{scratch.path() / "store"};
        const auto gamepack{scratch.path() / "absent-gamepack.toml"};
        std::error_code error;
        expect(fs::create_directories(store / "mods", error));
        expect(!error);

        auto server{run_cli("refrain-server",
                            {"--gamepack", gamepack.string(), "--mods",
                             store.string(), "--check"},
                            scratch.path())};
        auto tools{run_cli(
            "refrain-tools",
            {"mods", "lock", "-g", gamepack.string(), "--mods", store.string()},
            scratch.path())};
        expect(server.has_value() && server->exit_code == 1);
        expect(tools.has_value() && tools->exit_code == 1);
        if (server && tools) {
            expect(server->err.find("io_error") != std::string::npos);
            expect(tools->err.find("io_error") != std::string::npos);
            expect(tools->err.find("require auto_scan") == std::string::npos);
        }

        // Both the gamepack and the --mods root are invalid: the gamepack
        // error still comes first on both sides.
        const auto absent_store{scratch.path() / "absent-store"};
        auto both_server{run_cli("refrain-server",
                                 {"--gamepack", gamepack.string(), "--mods",
                                  absent_store.string(), "--check"},
                                 scratch.path())};
        auto both_tools{run_cli("refrain-tools",
                                {"mods", "lock", "-g", gamepack.string(),
                                 "--mods", absent_store.string()},
                                scratch.path())};
        expect(both_server.has_value() && both_server->exit_code == 1);
        expect(both_tools.has_value() && both_tools->exit_code == 1);
        if (both_server && both_tools) {
            expect(both_server->err.find("io_error") != std::string::npos);
            expect(both_tools->err.find("io_error") != std::string::npos);
            expect(both_tools->err.find("mod store root") == std::string::npos);
        }
    };

    "tools CLI: an explicit --mods root without mods/ exits 2"_test = [] {
        if (on_windows()) {
            return;
        }
        test_support::scratch_directory scratch{};
        std::error_code error;
        expect(fs::create_directories(scratch.path() / "empty-store", error));
        expect(!error);
        auto result{run_cli("refrain-tools",
                            {"mods", "lock", "-g",
                             source_path("gamepack/gamepack.toml"), "--mods",
                             (scratch.path() / "empty-store").string()},
                            scratch.path())};
        expect(result.has_value());
        if (!result) {
            return;
        }
        expect(result->exit_code == 2);
        expect(result->err.find("has no 'mods' directory") !=
               std::string::npos);
    };

    "server CLI: --content-store with --no-auto-scan skips inbox auto-install "
    "and loads the pinned composition"_test = [] {
        if (on_windows()) {
            return;
        }
        test_support::scratch_directory scratch{};
        std::string public_key_hex{};
        auto keypair{
            pack_signed_fixture(scratch.path() / "a.rfmod", public_key_hex)};
        expect(keypair.has_value());
        if (!keypair) {
            return;
        }
        const auto store{scratch.path() / "store"};
        const auto inbox{scratch.path() / "inbox"};
        std::error_code error;
        expect(fs::create_directories(inbox, error));
        expect(!error);
        fs::copy_file(scratch.path() / "a.rfmod", inbox / "a.rfmod",
                      fs::copy_options::overwrite_existing, error);
        expect(!error);

        auto result{
            run_cli("refrain-server",
                    {"--gamepack", source_path("gamepack/gamepack.toml"),
                     "--content-store", store.string(), "--content-inbox",
                     inbox.string(), "--no-auto-scan",
                     "--content-require-signature", "--content-trusted-key",
                     fmt::format("{}:{}", ci_key_id, public_key_hex),
                     "--dump-gamepack"},
                    scratch.path())};
        expect(result.has_value());
        if (!result) {
            return;
        }
        expect(result->exit_code == 0);
        expect(result->combined().find(
                   "skipped refrain.test.rfmod 1.0.0 because auto_install is "
                   "off") != std::string::npos);
        expect(!fs::exists(store / "mods/refrain.test.rfmod/1.0.0.json"));
        expect(fs::exists(inbox / "a.rfmod"));
        expect(result->out.find("refrain.world.vanilla@1.0.0") !=
               std::string::npos);
        expect(result->out.find("refrain.test.rfmod") == std::string::npos);
    };

    "tools and server CLI: --require and opt-out resolve the same lock"_test =
        [] {
            if (on_windows()) {
                return;
            }
            test_support::scratch_directory scratch{};
            std::string public_key_hex{};
            auto keypair{pack_signed_fixture(scratch.path() / "a.rfmod",
                                             public_key_hex)};
            expect(keypair.has_value());
            if (!keypair) {
                return;
            }
            const auto store{scratch.path() / "store"};
            auto installed{run_cli(
                "refrain-tools",
                {"mods", "install", (scratch.path() / "a.rfmod").string(),
                 "--store", store.string(), "--key-hex", public_key_hex,
                 "--key-id", std::string{ci_key_id}},
                scratch.path())};
            expect(installed.has_value() && installed->exit_code == 0);
            if (!installed || installed->exit_code != 0) {
                return;
            }

            const auto gamepack{source_path("gamepack/gamepack.toml")};
            const auto server_lock{scratch.path() / "server.lock"};
            auto server{
                run_cli("refrain-server",
                        {"--gamepack", gamepack, "--mods", store.string(),
                         "--auto-scan", "--mods-lock", server_lock.string(),
                         "--require", "world", "--check"},
                        scratch.path())};
            expect(server.has_value() && server->exit_code == 0);
            const auto tools_lock{scratch.path() / "tools.lock"};
            const auto image{builtin_image_path()};
            expect(image.has_value());
            if (!image) {
                return;
            }
            auto tools{
                run_cli("refrain-tools",
                        {"mods", "lock", "-g", gamepack, "--mods",
                         store.string(), "--image", *image, "--lock",
                         tools_lock.string(), "--require", "world", "--write"},
                        scratch.path())};
            expect(tools.has_value() && tools->exit_code == 0);
            auto server_text{io::read_text(server_lock.string())};
            auto tools_text{io::read_text(tools_lock.string())};
            expect(server_text.has_value() && tools_text.has_value());
            if (server_text && tools_text) {
                expect(*server_text == *tools_text);
                expect(server_text->find("refrain.test.rfmod") !=
                       std::string::npos);
            }

            // With discovery disabled, neither binary reads or writes a lock:
            // both resolve the pinned composition and enforce --require.
            const auto pinned_dir{scratch.path() / "pinned"};
            std::error_code error;
            expect(fs::create_directories(pinned_dir, error));
            expect(!error);
            auto text{io::read_text(gamepack)};
            expect(text.has_value());
            if (!text) {
                return;
            }
            constexpr std::string_view scan_on{"auto_scan = true"};
            const auto at{text->find(scan_on)};
            expect(at != std::string::npos);
            if (at == std::string::npos) {
                return;
            }
            text->replace(at, scan_on.size(), "auto_scan = false");
            const auto pinned_gamepack{pinned_dir / "gamepack.toml"};
            expect(io::write_text(pinned_gamepack.string(), *text).has_value());

            auto pinned_server{run_cli("refrain-server",
                                       {"--gamepack", pinned_gamepack.string(),
                                        "--no-auto-scan", "--require", "world",
                                        "--dump-gamepack"},
                                       scratch.path())};
            expect(pinned_server.has_value() && pinned_server->exit_code == 0);
            if (pinned_server) {
                expect(pinned_server->out.find("refrain.world.vanilla@1.0.0") !=
                       std::string::npos);
                expect(pinned_server->out.find("refrain.test.rfmod") ==
                       std::string::npos);
            }
            auto pinned_tools{run_cli(
                "refrain-tools",
                {"mods", "lock", "-g", pinned_gamepack.string(),
                 "--no-auto-scan", "--require", "world", "--image", *image},
                scratch.path())};
            if (pinned_tools) {
                expect(pinned_tools->out.find(
                           "is missing; re-run with --write to create it") !=
                       std::string::npos);
            }
            expect(!fs::exists(pinned_dir / "mods.lock"));

            auto missing_server{run_cli(
                "refrain-server",
                {"--gamepack", pinned_gamepack.string(), "--no-auto-scan",
                 "--require", "refrain.no-such-service", "--dump-gamepack"},
                scratch.path())};
            expect(missing_server.has_value() &&
                   missing_server->exit_code != 0);
            auto missing_tools{
                run_cli("refrain-tools",
                        {"mods", "lock", "-g", pinned_gamepack.string(),
                         "--no-auto-scan", "--require",
                         "refrain.no-such-service", "--image", *image},
                        scratch.path())};
            expect(missing_tools.has_value() && missing_tools->exit_code != 0);
            if (missing_tools) {
                expect(missing_tools->combined().find(
                           "refrain.no-such-service") != std::string::npos);
            }
        };
};
