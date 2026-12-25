// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/core/config.hpp>
#include <refrain/core/io.hpp>

#include <boost/ut.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

namespace {

using namespace boost::ut;

namespace config = refrain::core::config;
using refrain::core::config::document;

constexpr std::string_view sample_text{R"(title = "Refrain"
enabled = true
revision = 42
ratio = 0.5
"quoted key" = 7
"dotted.key" = 8
mixed = [1, "two"]

[gamepack]
id = "vanilla"
version = 1
tags = ["a", "b"]

[mods]
list = ["alpha", "beta"]
)"};

/// Unique file path under the system temp directory (parallel-safe enough for
/// one test process; the path is removed by the test that created it).
[[nodiscard]] auto make_temp_path(std::string_view suffix)
    -> std::filesystem::path {
    const auto stamp{
        std::chrono::steady_clock::now().time_since_epoch().count()};
    return std::filesystem::temp_directory_path() /
           ("refrain_config_test_" + std::to_string(stamp) +
            std::string{suffix});
}

void remove_quietly(const std::filesystem::path &path) noexcept {
    auto error{std::error_code{}};
    std::filesystem::remove(path, error);
}

} // namespace

namespace {

using namespace boost::ut;

using refrain::core::config::layer;

/// Unique temporary directory for one store test.
[[nodiscard]] auto make_temp_dir() -> std::filesystem::path {
    const auto stamp{
        std::chrono::steady_clock::now().time_since_epoch().count()};
    const auto path{std::filesystem::temp_directory_path() /
                    ("refrain_config_store_" + std::to_string(stamp))};
    std::error_code error;
    std::filesystem::create_directories(path, error);
    return path;
}

void write_text_file(const std::filesystem::path &path, std::string_view text) {
    std::ofstream stream{path, std::ios::binary | std::ios::trunc};
    stream << text;
}

[[nodiscard]] auto read_text_file(const std::filesystem::path &path)
    -> std::string {
    std::ifstream stream{path, std::ios::binary};
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    return buffer.str();
}

// Registered at static init; test/main.cpp runs it via cfg<override>.run().
suite config_tests = [] {
    "config/parse_text scalars and nested tables"_test = [] {
        const auto parsed{document::parse_text(sample_text, "sample.toml")};
        expect(static_cast<bool>(parsed));
        expect(parsed->origin() == "sample.toml");

        expect(parsed->get_string("title", "") == "Refrain");
        expect(parsed->get_bool("enabled", false));
        expect(parsed->get_int64("revision", 0) == 42);
        expect(parsed->get_double("ratio", 0.0) == 0.5);

        // Dotted paths traverse nested tables.
        expect(parsed->get_string("gamepack.id", "") == "vanilla");
        expect(parsed->get_int64("gamepack.version", 0) == 1);
    };

    "config/parse_text quoted keys"_test = [] {
        const auto parsed{document::parse_text(sample_text)};

        // A quoted key without a dot behaves like a bare key.
        expect(parsed->get_int64("quoted key", 0) == 7);

        // Dotted-path lookup splits on '.', so a quoted key that contains a
        // dot is only reachable through keys()/dump().
        expect(!parsed->contains("dotted.key"));
        const auto root_keys{parsed->keys("")};
        expect(root_keys.end() !=
               std::find(root_keys.begin(), root_keys.end(), "dotted.key"));
    };

    "config/missing keys return fallbacks"_test = [] {
        const auto parsed{document::parse_text("value = 1")};

        expect(!parsed->contains("missing"));
        expect(parsed->get_bool("missing", true));
        expect(parsed->get_int64("missing", -7) == -7);
        expect(parsed->get_double("missing", 1.5) == 1.5);
        expect(parsed->get_string("missing", "fallback") == "fallback");
        const auto fallback{std::array<std::string_view, 2>{"a", "b"}};
        expect(parsed->get_strings("missing", fallback) ==
               std::vector<std::string>{"a", "b"});
    };

    "config/type mismatches return fallbacks"_test = [] {
        const auto parsed{document::parse_text(sample_text)};

        // An integer is not a bool/double, a bool is not an integer.
        expect(!parsed->get_bool("revision", false));
        expect(parsed->get_double("revision", 9.5) == 9.5);
        expect(parsed->get_int64("enabled", -1) == -1);
        expect(parsed->get_string("enabled", "not a string") == "not a string");

        // A mixed array is not an array of strings.
        expect(parsed->get_int64("mixed", -1) == -1);
        const auto fallback{std::array<std::string_view, 1>{"fallback"}};
        expect(parsed->get_strings("mixed", fallback) ==
               std::vector<std::string>{"fallback"});
    };

    "config/get_strings returns array elements"_test = [] {
        const auto parsed{document::parse_text(sample_text)};

        expect(parsed->get_strings("gamepack.tags") ==
               std::vector<std::string>{"a", "b"});
        expect(parsed->get_strings("mods.list") ==
               std::vector<std::string>{"alpha", "beta"});
    };

    "config/keys returns sorted direct children"_test = [] {
        const auto parsed{document::parse_text(sample_text)};

        expect(parsed->keys("") ==
               (std::vector<std::string>{"dotted.key", "enabled", "gamepack",
                                         "mixed", "mods", "quoted key", "ratio",
                                         "revision", "title"}));
        expect(parsed->keys("gamepack") ==
               (std::vector<std::string>{"id", "tags", "version"}));
        expect(parsed->keys("mods").size() == 1U);

        expect(parsed->keys("missing").empty());
        expect(parsed->keys("title").empty()); // not a table
    };

    "config/contains reports nested keys"_test = [] {
        const auto parsed{document::parse_text(sample_text)};

        expect(parsed->contains("title"));
        expect(parsed->contains("gamepack"));
        expect(parsed->contains("gamepack.id"));
        expect(!parsed->contains("gamepack.missing"));
        expect(!parsed->contains("title.nested"));

        // The empty dotted key is "missing", matching every get_*() (which
        // fall back for ""); the document root is addressed through the
        // literal-path API instead.
        expect(!parsed->contains(""));
        expect(parsed->contains_at({}));
        expect(parsed->get_string("", "fallback") == "fallback");
    };

    "config/empty document is valid"_test = [] {
        const auto parsed{document::parse_text("")};
        expect(static_cast<bool>(parsed));
        expect(parsed->keys("").empty());
        expect(parsed->dump().empty());
    };

    "config/dump is deterministic TOML"_test = [] {
        const auto parsed{document::parse_text("b = 2\na = 1")};

        const auto first{parsed->dump()};
        expect(first == parsed->dump());
        expect(first.find("a = 1") != std::string::npos);
        expect(first.find("b = 2") != std::string::npos);
        expect(!first.empty());
        expect(first.find('[') == std::string::npos); // no nested tables here
    };

    "config/copies share the parsed document"_test = [] {
        const auto original{document::parse_text("value = 3", "origin.toml")};
        const auto copy{*original};

        expect(copy.get_int64("value", 0) == 3);
        expect(copy.origin() == "origin.toml");
        expect(original->get_int64("value", 0) == 3);
    };

    "config/parse_file reads a TOML file"_test = [] {
        const auto path{make_temp_path(".toml")};
        {
            auto out{std::ofstream{path}};
            expect(static_cast<bool>(out));
            out << "name = \"sample\"\ncount = 5\n[section]\nkey = true\n";
        }

        const auto parsed{document::parse_file(path.string())};
        expect(static_cast<bool>(parsed));
        if (parsed) {
            expect(parsed->origin() == path.string());
            expect(parsed->get_string("name", "") == "sample");
            expect(parsed->get_int64("count", 0) == 5);
            expect(parsed->get_bool("section.key", false));
        }
        remove_quietly(path);
    };

    "config/parse_file reports io_error for missing file"_test = [] {
        const auto path{make_temp_path(".toml")}; // deliberately never created
        const auto parsed{document::parse_file(path.string())};

        expect(!parsed);
        expect(parsed.error().code == refrain::error_code::io_error);
        expect(parsed.error().message.find(path.string()) != std::string::npos);
    };

    "config/parse_file enforces the manifest read limit"_test = [] {
        const auto path{make_temp_path("-oversized.toml")};
        {
            auto out{std::ofstream{path}};
            expect(static_cast<bool>(out));
            out << "# oversized manifest\n";
        }
        // Grow the file past the 16 MiB default without writing 16 MiB: the
        // TOML parser never sees it because the read limit fails first.
        constexpr std::uintmax_t size_limit{16U * 1024U * 1024U};
        std::error_code resize_error;
        std::filesystem::resize_file(path, size_limit + 1U, resize_error);
        if (resize_error) {
            remove_quietly(path);
            return; // filesystem without resize support
        }

        const auto parsed{document::parse_file(path.string())};
        expect(!parsed);
        if (!parsed) {
            expect(parsed.error().code ==
                   refrain::error_code::invalid_argument);
        }
        // An explicit smaller limit is forwarded, not ignored.
        const auto tight{document::parse_file(
            path.string(), refrain::core::io::read_options{
                               .max_bytes = 8U, .allow_symlink = false})};
        expect(!tight);
        if (!tight) {
            expect(tight.error().code == refrain::error_code::invalid_argument);
        }
        remove_quietly(path);
    };

    "config/parse errors carry origin line and column"_test = [] {
        const auto parsed{document::parse_text("enabled = trUe", "bad.toml")};

        expect(!parsed);
        expect(parsed.error().code == refrain::error_code::parse_error);
        expect(parsed.error().message.find("bad.toml:1:") != std::string::npos);
    };

    "config/literal paths address quoted table keys"_test = [] {
        constexpr std::string_view manifest{R"([mods]
list = ["refrain.sim.vanilla@1"]

[mods."refrain.sim.vanilla"]
difficulty = "normal"
requires = ["refrain.world.vanilla@1"]
)"};
        const auto parsed{document::parse_text(manifest)};

        const auto table_path{
            std::array<std::string_view, 2>{"mods", "refrain.sim.vanilla"}};
        expect(parsed->contains_at(table_path));
        expect(parsed->contains_at(std::array<std::string_view, 3>{
            "mods", "refrain.sim.vanilla", "difficulty"}));
        expect(!parsed->contains_at(
            std::array<std::string_view, 2>{"mods", "refrain"}));

        const auto requires_values =
            parsed->get_strings_at(std::array<std::string_view, 3>{
                "mods", "refrain.sim.vanilla", "requires"});
        expect(static_cast<bool>(requires_values));
        if (requires_values) {
            expect(*requires_values ==
                   std::vector<std::string>{"refrain.world.vanilla@1"});
        }

        expect(parsed->kind_at(table_path) ==
               refrain::core::config::value_kind::table);
        expect(parsed->kind_at(std::array<std::string_view, 3>{
                   "mods", "refrain.sim.vanilla", "difficulty"}) ==
               refrain::core::config::value_kind::string);

        const auto missing =
            parsed->get_strings_at(std::array<std::string_view, 3>{
                "mods", "refrain.sim.vanilla", "missing"});
        expect(!missing);
        expect(missing.error().code == refrain::error_code::not_found);
        const auto wrong_type =
            parsed->get_strings_at(std::array<std::string_view, 3>{
                "mods", "refrain.sim.vanilla", "difficulty"});
        expect(!wrong_type);
        expect(wrong_type.error().code == refrain::error_code::parse_error);

        const auto settings = parsed->dump_table_at(
            table_path, std::array<std::string_view, 1>{"requires"});
        expect(settings.find("difficulty = 'normal'") != std::string::npos ||
               settings.find("difficulty = \"normal\"") != std::string::npos);
        expect(settings.find("requires") == std::string::npos);
        expect(parsed->dump_table_at(table_path).find("requires") !=
               std::string::npos);

        // Not a table / missing paths dump nothing.
        expect(parsed
                   ->dump_table_at(std::array<std::string_view, 3>{
                       "mods", "refrain.sim.vanilla", "difficulty"})
                   .empty());
        expect(parsed
                   ->dump_table_at(
                       std::array<std::string_view, 2>{"mods", "missing"})
                   .empty());
    };

    "config/literal-path scalar getters and keys_at"_test = [] {
        constexpr std::string_view text{R"([manifest]
size = 12
enabled = true
name = "x"

[files]
"a/b.json" = { size = 3 }
"c d/e.json" = { size = 4 }
)"};
        const auto parsed{document::parse_text(text)};
        expect(static_cast<bool>(parsed));
        if (!parsed) {
            return;
        }
        // Literal components: no dotted-path splitting, so keys containing
        // dots/slashes/spaces stay addressable.
        const auto at = [](std::initializer_list<std::string_view> parts) {
            return std::vector<std::string_view>{parts};
        };

        auto size{parsed->get_int64_at(at({"manifest", "size"}))};
        expect(static_cast<bool>(size));
        if (size) {
            expect(*size == 12);
        }
        auto enabled{parsed->get_bool_at(at({"manifest", "enabled"}))};
        expect(static_cast<bool>(enabled));
        if (enabled) {
            expect(*enabled);
        }
        // TOML integers are not booleans and vice versa.
        auto wrong_bool{parsed->get_bool_at(at({"manifest", "size"}))};
        expect(!wrong_bool);
        expect(wrong_bool.error().code == refrain::error_code::parse_error);
        auto wrong_int{parsed->get_int64_at(at({"manifest", "name"}))};
        expect(!wrong_int);
        expect(wrong_int.error().code == refrain::error_code::parse_error);
        auto missing{parsed->get_int64_at(at({"manifest", "nope"}))};
        expect(!missing);
        expect(missing.error().code == refrain::error_code::not_found);

        auto file_keys{parsed->keys_at(at({"files"}))};
        expect(static_cast<bool>(file_keys));
        if (file_keys) {
            expect(*file_keys ==
                   (std::vector<std::string>{"a/b.json", "c d/e.json"}));
        }
        auto root_keys{parsed->keys_at({})};
        expect(static_cast<bool>(root_keys));
        if (root_keys) {
            expect(*root_keys ==
                   (std::vector<std::string>{"files", "manifest"}));
        }
        auto absent_table{parsed->keys_at(at({"nope"}))};
        expect(!absent_table);
        expect(absent_table.error().code == refrain::error_code::not_found);
        auto scalar_table{parsed->keys_at(at({"manifest", "name"}))};
        expect(!scalar_table);
        expect(scalar_table.error().code == refrain::error_code::parse_error);
        // keys_at on a nested table path (quoted keys are separate components).
        auto record_keys{parsed->keys_at(at({"files", "a/b.json"}))};
        expect(static_cast<bool>(record_keys));
        if (record_keys) {
            expect(*record_keys == (std::vector<std::string>{"size"}));
        }
    };

    "config/store mounts namespaces and isolates keys"_test = [] {
        const auto root{make_temp_dir()};
        write_text_file(root / "network.toml", "port = 25565\nmotd = \"hi\"\n");
        write_text_file(root / "world.toml", "level_name = \"world\"\n");
        config::store store;
        expect(static_cast<bool>(store.mount(
            {.name = "network", .path = (root / "network.toml").string()})));
        expect(static_cast<bool>(store.mount(
            {.name = "world", .path = (root / "world.toml").string()})));
        expect(static_cast<bool>(store.load_all()));
        expect(store.names() == (std::vector<std::string>{"network", "world"}));

        const auto network{store.module("network")};
        expect(static_cast<bool>(network));
        if (!network) {
            return;
        }
        expect(network->name() == "network");
        expect(network->contains("port"));
        expect(network->get_int64("port", 0) == 25565);
        expect(network->get_string("motd", "") == "hi");
        expect(network->get_strings("motd") == (std::vector<std::string>{}));
        expect(network->kind("port") == config::value_kind::integer);
        expect(network->kind("missing") == config::value_kind::missing);
        expect(!network->contains("level_name"));

        const auto missing{store.module("missing")};
        expect(!missing);
        if (!missing) {
            expect(missing.error().code == refrain::error_code::not_found);
        }

        const auto duplicate{store.mount(
            {.name = "network", .path = (root / "network.toml").string()})};
        expect(!duplicate);
        if (!duplicate) {
            expect(duplicate.error().code ==
                   refrain::error_code::already_exists);
        }
    };

    "config/store reads a TOML file and a missing mount is empty"_test = [] {
        config::store store;
        const auto path{std::string{REFRAIN_SOURCE_DIR} +
                        "/test/fixtures/gamepack/data-only.toml"};
        expect(static_cast<bool>(store.mount({.name = "game", .path = path})));
        expect(static_cast<bool>(store.load_all()));
        const auto game{store.module("game")};
        expect(static_cast<bool>(game));
        if (!game) {
            return;
        }
        expect(game->get_string("gamepack.id", "") == "refrain.test.data_only");
        expect(game->get_string("gamepack.abi", "") == "1");
        expect(game->get_strings("mods.list") ==
               (std::vector<std::string>{"refrain.test.content@1.0.0",
                                         "refrain.test.data@1.0.0"}));

        expect(static_cast<bool>(
            store.mount({.name = "missing",
                         .path = "/nonexistent/refrain-config-missing.toml"})));
        expect(static_cast<bool>(store.load_all()));
        const auto missing{store.module("missing")};
        expect(static_cast<bool>(missing));
        if (missing) {
            expect(!missing->contains("x"));
        }
    };

    // A namespace file that cannot be inspected is an error, not "absent": a
    // mounted file that exists but is unreadable must fail closed instead of
    // silently running on defaults the operator never chose.
    "config/store fails closed for an uninspectable namespace file"_test = [] {
        const auto root{make_temp_dir()};
        // A directory mounted as a namespace file exists but has no content.
        std::error_code error;
        std::filesystem::create_directories(root / "as-directory", error);
        config::store blocking;
        expect(static_cast<bool>(blocking.mount(
            {.name = "game", .path = (root / "as-directory").string()})));
        const auto blocking_loaded{blocking.load_all()};
        expect(!blocking_loaded);
        if (!blocking_loaded) {
            expect(blocking_loaded.error().code ==
                   refrain::error_code::io_error);
        }

#if !defined(_WIN32)
        // A path component that is a regular file reports ENOTDIR when the
        // path is inspected; an implementation that ignores the status error
        // would treat the file as absent and fall back to defaults.
        const auto file{root / "plain-file"};
        write_text_file(file, "not a directory\n");
        config::store store;
        expect(static_cast<bool>(store.mount(
            {.name = "game", .path = (file / "config.toml").string()})));
        const auto loaded{store.load_all()};
        expect(!loaded);
        if (!loaded) {
            expect(loaded.error().code == refrain::error_code::io_error);
            expect(loaded.error().message.find("config") != std::string::npos);
        }
#endif

        std::filesystem::remove_all(root, error);
    };

    "config/store reports the mounted file path"_test = [] {
        config::store store;
        const auto path{std::string{REFRAIN_SOURCE_DIR} +
                        "/test/fixtures/gamepack/data-only.toml"};
        expect(static_cast<bool>(store.mount({.name = "game", .path = path})));
        const auto mounted{store.path("game")};
        expect(static_cast<bool>(mounted));
        if (mounted) {
            expect(*mounted == path);
            expect(store.path("game").value() == path);
        }
        const auto missing{store.path("missing")};
        expect(!missing);
        if (!missing) {
            expect(missing.error().code == refrain::error_code::not_found);
        }
    };

    "config/default origin is memory"_test = [] {
        const auto parsed{document::parse_text("x = 1")};
        expect(static_cast<bool>(parsed));
        expect(parsed->origin() == "<memory>");
    };

    "config/store keeps namespaces isolated and merges defaults"_test = [] {
        const auto dir{make_temp_dir()};
        write_text_file(dir / "network.toml",
                        "port = 25565\n[status]\nmotd = \"user\"\n");
        write_text_file(dir / "network.defaults.toml",
                        "port = 1\n[status]\nenabled = true\n"
                        "motd = \"default\"\n");
        write_text_file(dir / "world.toml", "path = \"w\"\n");

        auto store{refrain::core::config::store::empty()};
        expect(static_cast<bool>(store.mount(
            {.name = "network",
             .path = (dir / "network.toml").string(),
             .defaults_path = (dir / "network.defaults.toml").string()})));
        expect(static_cast<bool>(store.mount(
            {.name = "world", .path = (dir / "world.toml").string()})));
        expect(static_cast<bool>(store.load_all()));

        auto network{store.module("network")};
        expect(static_cast<bool>(network));
        if (network) {
            expect(network->get_int64("port", 0) == 25565);
            expect(network->kind("port") ==
                   refrain::core::config::value_kind::integer);
            expect(network->kind("missing") ==
                   refrain::core::config::value_kind::missing);
            expect(network->get_bool("status.enabled", false));
            expect(network->get_string("status.motd", "") == "user");
            expect(network->contains("status.motd"));
            expect(!network->contains("path"));
        }
        auto world{store.module("world")};
        expect(static_cast<bool>(world));
        if (world) {
            expect(world->get_string("path", "") == "w");
            expect(!world->contains("port"));
        }
        auto missing{store.module("missing")};
        expect(!missing);
        expect(missing.error().code == refrain::error_code::not_found);

        expect(static_cast<bool>(store.mount(
                   {.name = "network",
                    .path = (dir / "other.toml").string()})) == false);
        auto bad{store.mount({.name = "bad name", .path = "x.toml"})};
        expect(!bad);
        expect(bad.error().code == refrain::error_code::invalid_argument);
        std::error_code error;
        std::filesystem::remove_all(dir, error);
    };

    "config/store routes writes and saves only the dirty namespace"_test = [] {
        const auto dir{make_temp_dir()};
        write_text_file(dir / "network.toml", "port = 25565\n");
        write_text_file(dir / "world.toml", "path = \"w\"\n");

        auto store{refrain::core::config::store::empty()};
        expect(static_cast<bool>(store.mount(
            {.name = "network", .path = (dir / "network.toml").string()})));
        expect(static_cast<bool>(store.mount(
            {.name = "world", .path = (dir / "world.toml").string()})));
        expect(static_cast<bool>(store.load_all()));

        expect(!store.dirty("network"));
        expect(static_cast<bool>(store.set_int64("network", "port", 25566)));
        expect(store.dirty("network"));
        expect(!store.dirty("world"));
        expect(static_cast<bool>(store.save("network")));
        expect(!store.dirty("network"));

        const auto network_text{read_text_file(dir / "network.toml")};
        expect(network_text.find("25566") != std::string::npos);
        const auto world_text{read_text_file(dir / "world.toml")};
        expect(world_text.find("path = \"w\"") != std::string::npos);

        expect(static_cast<bool>(store.set_string("world", "path", "w2")));
        expect(static_cast<bool>(store.save_all()));
        const auto world_after{read_text_file(dir / "world.toml")};
        expect(world_after.find("w2") != std::string::npos);

        // Overrides win over the file and are never persisted.
        expect(static_cast<bool>(
            store.set_int64("network", "port", 1234, layer::override)));
        auto network{store.module("network")};
        expect(static_cast<bool>(network));
        if (network) {
            expect(network->get_int64("port", 0) == 1234);
        }
        expect(static_cast<bool>(store.save("network")));
        expect(read_text_file(dir / "network.toml").find("1234") ==
               std::string::npos);

        // fallback sits below user and override, and is never persisted.
        expect(static_cast<bool>(
            store.set_int64("network", "port", 5, layer::fallback)));
        auto layered{store.module("network")};
        expect(static_cast<bool>(layered));
        if (layered) {
            expect(layered->get_int64("port", 0) == 1234);
        }
        expect(
            static_cast<bool>(store.erase("network", "port", layer::override)));
        auto user_layer{store.module("network")};
        expect(static_cast<bool>(user_layer));
        if (user_layer) {
            expect(user_layer->get_int64("port", 0) == 25566);
        }
        expect(static_cast<bool>(store.erase("network", "port", layer::user)));
        auto fallback_layer{store.module("network")};
        expect(static_cast<bool>(fallback_layer));
        if (fallback_layer) {
            expect(fallback_layer->get_int64("port", 0) == 5);
        }
        expect(static_cast<bool>(store.save("network")));
        expect(read_text_file(dir / "network.toml").find("port") ==
               std::string::npos);

        // A parent leaf and its descendants cannot coexist.
        expect(static_cast<bool>(store.set_string("world", "status", "x")));
        auto conflict{store.set_string("world", "status.motd", "y")};
        expect(!conflict);
        expect(conflict.error().code == refrain::error_code::invalid_argument);

        std::error_code error;
        std::filesystem::remove_all(dir, error);
    };

    "config/store reloads one namespace and reports parse errors"_test = [] {
        const auto dir{make_temp_dir()};
        write_text_file(dir / "network.toml", "port = 25565\n");
        auto store{refrain::core::config::store::empty()};
        expect(static_cast<bool>(store.mount(
            {.name = "network", .path = (dir / "network.toml").string()})));
        expect(static_cast<bool>(store.load_all()));
        auto initial{store.module("network")};
        expect(static_cast<bool>(initial));
        if (initial) {
            expect(initial->get_int64("port", 0) == 25565);
        }

        write_text_file(dir / "network.toml", "port = 25567\n");
        expect(static_cast<bool>(store.reload("network")));
        auto reloaded{store.module("network")};
        expect(static_cast<bool>(reloaded));
        if (reloaded) {
            expect(reloaded->get_int64("port", 0) == 25567);
        }

        write_text_file(dir / "network.toml", "port = [\n");
        auto failure{store.reload("network")};
        expect(!failure);
        expect(failure.error().code == refrain::error_code::parse_error);
        // A failed reload keeps the previous snapshot.
        auto kept{store.module("network")};
        expect(static_cast<bool>(kept));
        if (kept) {
            expect(kept->get_int64("port", 0) == 25567);
        }

        std::error_code error;
        std::filesystem::remove_all(dir, error);
    };

    "config/store keeps views immutable across writes and reloads"_test = [] {
        const auto dir{make_temp_dir()};
        const auto path{(dir / "network.toml").string()};
        write_text_file(path, "port = 25565\nmotd = \"alpha\"\n");
        config::store store;
        expect(
            static_cast<bool>(store.mount({.name = "network", .path = path})));
        expect(static_cast<bool>(store.load_all()));

        const auto first{store.module("network")};
        const auto second{store.module("network")};
        expect(static_cast<bool>(first) && static_cast<bool>(second));
        if (!first || !second) {
            return;
        }
        expect(first->get_int64("port", 0) == 25565);
        expect(second->get_int64("port", 0) == 25565);

        expect(static_cast<bool>(store.set_int64("network", "port", 25566)));
        const auto after_write{store.module("network")};
        expect(static_cast<bool>(after_write));
        if (after_write) {
            expect(after_write->get_int64("port", 0) == 25566);
        }
        expect(first->get_int64("port", 0) == 25565);
        expect(second->get_int64("port", 0) == 25565);

        expect(static_cast<bool>(refrain::core::io::atomic_write_text(
            path, "port = 25567\nmotd = \"beta\"\n")));
        expect(static_cast<bool>(store.reload("network")));
        const auto after_reload{store.module("network")};
        expect(static_cast<bool>(after_reload));
        if (after_reload) {
            expect(after_reload->get_int64("port", 0) == 25567);
            expect(after_reload->get_string("motd", "") == "beta");
        }
        expect(first->get_string("motd", "") == "alpha");
        expect(second->get_string("motd", "") == "alpha");
        expect(first->get_int64("port", 0) == 25565);

        std::error_code error;
        std::filesystem::remove_all(dir, error);
    };

    "config/store lazily publishes a stable snapshot under concurrent reads"_test =
        [] {
            const auto dir{make_temp_dir()};
            const auto path{(dir / "network.toml").string()};
            write_text_file(path, "port = 25565\n");
            config::store store;
            expect(static_cast<bool>(
                store.mount({.name = "network", .path = path})));

            constexpr auto reader_count{4};
            constexpr auto iterations{200};
            std::atomic<bool> consistent{true};
            std::vector<std::jthread> readers;
            for (auto index = 0; index < reader_count; ++index) {
                readers.emplace_back([&] {
                    for (auto iteration = 0; iteration < iterations;
                         ++iteration) {
                        const auto network{store.module("network")};
                        if (!network || !network->valid() ||
                            network->name() != "network" ||
                            network->contains("port")) {
                            consistent.store(false);
                            break;
                        }
                    }
                });
            }
            readers.clear();
            expect(consistent.load());
            expect(static_cast<bool>(store.load_all()));
            const auto loaded{store.module("network")};
            expect(static_cast<bool>(loaded));
            if (loaded) {
                expect(loaded->get_int64("port", 0) == 25565);
            }

            std::error_code error;
            std::filesystem::remove_all(dir, error);
        };

    "config/store publishes consistent snapshots under concurrent reads and reloads"_test =
        [] {
            const auto dir{make_temp_dir()};
            const auto network_path{(dir / "network.toml").string()};
            const auto world_path{(dir / "world.toml").string()};
            expect(static_cast<bool>(refrain::core::io::atomic_write_text(
                network_path, "port = 25565\nmotd = \"alpha\"\n")));
            expect(static_cast<bool>(refrain::core::io::atomic_write_text(
                world_path, "version = 0\n")));

            config::store store;
            expect(static_cast<bool>(
                store.mount({.name = "network", .path = network_path})));
            expect(static_cast<bool>(
                store.mount({.name = "world", .path = world_path})));

            constexpr auto reader_count{4};
            constexpr auto reader_iterations{250};
            constexpr auto reloader_iterations{100};
            std::atomic<bool> consistent{true};
            std::atomic<bool> done{false};
            std::vector<std::jthread> workers;

            for (auto index = 0; index < reader_count; ++index) {
                workers.emplace_back([&] {
                    for (auto iteration = 0; iteration < reader_iterations;
                         ++iteration) {
                        const auto network{store.module("network")};
                        const auto world{store.module("world")};
                        if (!network || !world ||
                            network->name() != "network" ||
                            world->name() != "world") {
                            consistent.store(false);
                            break;
                        }
                        const auto port{network->get_int64("port", -1)};
                        const auto motd{network->get_string("motd", "")};
                        const auto network_intact{
                            (port == -1 && motd.empty()) ||
                            (port == 25565 && motd == "alpha") ||
                            (port == 25566 && motd == "beta")};
                        const auto version{world->get_int64("version", -1)};
                        const auto world_intact{version == -1 ||
                                                (version >= 0 && version <= 2)};
                        const auto names{store.names()};
                        const auto mounted_path{store.path("network")};
                        if (!network_intact || !world_intact ||
                            names != (std::vector<std::string>{"network",
                                                               "world"}) ||
                            !mounted_path || *mounted_path != network_path) {
                            consistent.store(false);
                            break;
                        }
                        (void)store.dirty("network");
                    }
                });
            }

            workers.emplace_back([&] {
                for (auto iteration = 0; iteration < reloader_iterations;
                     ++iteration) {
                    const auto text{iteration % 2 == 0
                                        ? "port = 25565\nmotd = \"alpha\"\n"
                                        : "port = 25566\nmotd = \"beta\"\n"};
                    if (!refrain::core::io::atomic_write_text(network_path,
                                                              text)) {
                        consistent.store(false);
                        break;
                    }
                    const auto status{iteration % 3 == 0
                                          ? store.load_all()
                                          : store.reload("network")};
                    if (!status) {
                        consistent.store(false);
                        break;
                    }
                }
                done.store(true);
            });

            workers.emplace_back([&] {
                auto iteration = 0;
                while (!done.load()) {
                    auto status{store.set_int64("world", "version",
                                                iteration % 3,
                                                config::layer::override)};
                    if (!status) {
                        consistent.store(false);
                        break;
                    }
                    ++iteration;
                }
            });

            workers.clear();
            expect(consistent.load());
            expect(done.load());

            std::error_code error;
            std::filesystem::remove_all(dir, error);
        };

    "config/validate accepts a document that matches the schema"_test = [] {
        auto doc{document::parse_text(R"(name = "node-1"
port = 8080
)",
                                      "unit.toml")};
        expect(static_cast<bool>(doc));
        if (!doc) {
            return;
        }
        auto schema{config::make_table_schema(
            {config::schema_field{.name = "name",
                                  .type = config::make_string_schema()},
             config::schema_field{.name = "port",
                                  .type =
                                      config::make_integer_schema(1, 65535)}})};
        expect(doc->validate(*schema).has_value());
    };

    "config/validate reports an unknown field with its path"_test = [] {
        auto doc{document::parse_text(R"(name = "node-1"
extra = true
)",
                                      "unit.toml")};
        expect(static_cast<bool>(doc));
        if (!doc) {
            return;
        }
        auto schema{config::make_table_schema({config::schema_field{
            .name = "name", .type = config::make_string_schema()}})};
        auto checked{doc->validate(*schema)};
        expect(!checked.has_value());
        if (!checked) {
            expect(checked.error().code ==
                   refrain::error_code::invalid_argument);
            expect(checked.error().message.find("extra: unknown field") !=
                   std::string::npos)
                << checked.error().message;
        }
    };

    "config/validate reports a nested type mismatch with its path"_test = [] {
        auto doc{document::parse_text(R"([server]
port = "http"
)",
                                      "unit.toml")};
        expect(static_cast<bool>(doc));
        if (!doc) {
            return;
        }
        auto schema{config::make_table_schema({config::schema_field{
            .name = "server",
            .type = config::make_table_schema({config::schema_field{
                .name = "port",
                .type = config::make_integer_schema(1, 65535)}})}})};
        auto checked{doc->validate(*schema)};
        expect(!checked.has_value());
        if (!checked) {
            expect(checked.error().message.find("server.port") !=
                   std::string::npos)
                << checked.error().message;
            expect(checked.error().message.find("expected integer") !=
                   std::string::npos)
                << checked.error().message;
        }
    };

    "config/validate rejects an integer outside the allowed range"_test = [] {
        auto doc{document::parse_text("port = 70000\n", "unit.toml")};
        expect(static_cast<bool>(doc));
        if (!doc) {
            return;
        }
        auto schema{config::make_table_schema({config::schema_field{
            .name = "port", .type = config::make_integer_schema(1, 65535)}})};
        auto checked{doc->validate(*schema)};
        expect(!checked.has_value());
        if (!checked) {
            expect(checked.error().message.find("port") != std::string::npos);
            expect(checked.error().message.find("[1, 65535]") !=
                   std::string::npos)
                << checked.error().message;
        }
    };

    "config/validate reports a missing required field"_test = [] {
        auto doc{document::parse_text("port = 8080\n", "unit.toml")};
        expect(static_cast<bool>(doc));
        if (!doc) {
            return;
        }
        auto schema{config::make_table_schema(
            {config::schema_field{.name = "name",
                                  .type = config::make_string_schema(),
                                  .required = true},
             config::schema_field{.name = "port",
                                  .type =
                                      config::make_integer_schema(1, 65535)}})};
        auto checked{doc->validate(*schema)};
        expect(!checked.has_value());
        if (!checked) {
            expect(checked.error().message.find(
                       "name: missing required field") != std::string::npos)
                << checked.error().message;
        }
    };

    "config/validate checks array elements with indexed paths"_test = [] {
        auto doc{document::parse_text(R"(ports = [80, "http"]
)",
                                      "unit.toml")};
        expect(static_cast<bool>(doc));
        if (!doc) {
            return;
        }
        auto schema{config::make_table_schema({config::schema_field{
            .name = "ports",
            .type = config::make_array_schema(
                config::make_integer_schema(1, 65535))}})};
        auto checked{doc->validate(*schema)};
        expect(!checked.has_value());
        if (!checked) {
            expect(checked.error().message.find("ports[1]") !=
                   std::string::npos)
                << checked.error().message;
        }
    };

    "config/validate_at prefixes the literal path components"_test = [] {
        auto doc{document::parse_text(R"([gamepack]
id = "vanilla"
unknown = 1
)",
                                      "unit.toml")};
        expect(static_cast<bool>(doc));
        if (!doc) {
            return;
        }
        const std::array<std::string_view, 1> path{"gamepack"};
        auto schema{config::make_table_schema({config::schema_field{
            .name = "id", .type = config::make_string_schema()}})};
        auto checked{doc->validate_at(path, *schema)};
        expect(!checked.has_value());
        if (!checked) {
            expect(checked.error().message.find("gamepack.unknown") !=
                   std::string::npos)
                << checked.error().message;
        }
        const std::array<std::string_view, 2> missing{"gamepack", "absent"};
        auto absent{doc->validate_at(missing, *schema)};
        expect(!absent.has_value());
        if (!absent) {
            expect(absent.error().message.find("node is missing") !=
                   std::string::npos)
                << absent.error().message;
        }
    };

    "config/an unsupported field type fails when supplied and passes when "
    "omitted"_test = [] {
        auto supplied{document::parse_text("handle = 1\n", "unit.toml")};
        auto omitted{document::parse_text("name = \"n\"\n", "unit.toml")};
        expect(static_cast<bool>(supplied));
        expect(static_cast<bool>(omitted));
        if (!supplied || !omitted) {
            return;
        }
        auto schema{config::make_table_schema(
            {config::schema_field{
                 .name = "handle",
                 .type = config::make_unsupported_schema("handle:mod")},
             config::schema_field{.name = "name",
                                  .type = config::make_string_schema()}})};
        auto rejected{supplied->validate(*schema)};
        expect(!rejected.has_value());
        if (!rejected) {
            expect(rejected.error().message.find("handle") !=
                   std::string::npos);
            expect(rejected.error().message.find("cannot be configured") !=
                   std::string::npos)
                << rejected.error().message;
        }
        expect(omitted->validate(*schema).has_value());
    };

    "config/validate accepts only the declared enumeration values"_test = [] {
        auto valid{document::parse_text("face = 2\n", "unit.toml")};
        auto invalid{document::parse_text("face = 3\n", "unit.toml")};
        expect(static_cast<bool>(valid));
        expect(static_cast<bool>(invalid));
        if (!valid || !invalid) {
            return;
        }
        auto schema{config::make_table_schema({config::schema_field{
            .name = "face", .type = config::make_enum_schema({0, 1, 2})}})};
        expect(valid->validate(*schema).has_value());
        auto rejected{invalid->validate(*schema)};
        expect(!rejected.has_value());
        if (!rejected) {
            expect(rejected.error().message.find("face") != std::string::npos);
            expect(rejected.error().message.find("[0, 1, 2]") !=
                   std::string::npos)
                << rejected.error().message;
        }
    };

    "config/validate checks identifier strings"_test = [] {
        const auto accepts = [](std::string_view text) {
            auto doc{document::parse_text(
                "id = \"" + std::string{text} + "\"\n", "unit.toml")};
            if (!doc) {
                return false;
            }
            auto schema{config::make_table_schema({config::schema_field{
                .name = "id",
                .type = config::make_string_schema(
                    config::string_format::identifier)}})};
            return doc->validate(*schema).has_value();
        };
        expect(accepts("minecraft:block/stone"));
        expect(accepts("block/stone"));
        expect(!accepts("Minecraft:stone"));
        expect(!accepts("minecraft:stone:extra"));
        expect(!accepts("minecraft:../stone"));
        expect(!accepts("minecraft:"));
        expect(!accepts(""));

        auto doc{document::parse_text("id = \"Not Valid!\"\n", "unit.toml")};
        expect(static_cast<bool>(doc));
        if (!doc) {
            return;
        }
        auto schema{config::make_table_schema(
            {config::schema_field{.name = "id",
                                  .type = config::make_string_schema(
                                      config::string_format::identifier)}})};
        auto rejected{doc->validate(*schema)};
        expect(!rejected.has_value());
        if (!rejected) {
            expect(rejected.error().message.find("id") != std::string::npos);
            expect(rejected.error().message.find("resource identifier") !=
                   std::string::npos)
                << rejected.error().message;
        }
    };

    "config/validate checks uuid strings"_test = [] {
        const auto accepts = [](std::string_view text) {
            auto doc{document::parse_text(
                "id = \"" + std::string{text} + "\"\n", "unit.toml")};
            if (!doc) {
                return false;
            }
            auto schema{config::make_table_schema(
                {config::schema_field{.name = "id",
                                      .type = config::make_string_schema(
                                          config::string_format::uuid)}})};
            return doc->validate(*schema).has_value();
        };
        expect(accepts("12345678-1234-1234-1234-123456789abc"));
        expect(accepts("12345678-1234-1234-1234-123456789ABC"));
        expect(!accepts("12345678123412341234123456789abc"));
        expect(!accepts("12345678-1234-1234-1234-123456789ab"));
        expect(!accepts("12345678-1234-1234-1234-123456789abg"));
        expect(!accepts("12345678-1234-1234-1234-12345678-abc"));
    };

    "config/validate keeps untyped strings unconstrained"_test = [] {
        auto doc{document::parse_text("id = \"Not Valid!\"\n", "unit.toml")};
        expect(static_cast<bool>(doc));
        if (!doc) {
            return;
        }
        auto schema{config::make_table_schema({config::schema_field{
            .name = "id", .type = config::make_string_schema()}})};
        expect(doc->validate(*schema).has_value());
    };

    "config/apply_document overlays a namespace without persisting it"_test =
        [] {
            const auto root{make_temp_dir()};
            write_text_file(root / "mod.toml", "name = \"file\"\nkept = 7\n");
            config::store store;
            expect(static_cast<bool>(
                store.mount({.name = "mod/example",
                             .path = (root / "mod.toml").string()})));
            expect(static_cast<bool>(store.load_all()));

            auto document{config::document::parse_text(
                "name = \"overlay\"\nadded = 3\n")};
            expect(static_cast<bool>(document));
            if (!document) {
                return;
            }
            expect(store.apply_document("mod/example", *document).has_value());
            expect(!store.dirty("mod/example"));
            auto overlaid{store.module("mod/example")};
            expect(static_cast<bool>(overlaid));
            if (overlaid) {
                expect(overlaid->get_string("name", "") == "overlay");
                expect(overlaid->get_int64("kept", 0) == 7);
                expect(overlaid->get_int64("added", 0) == 3);
            }
            // Saving writes only the file layer, never the in-memory overlay.
            expect(store.save("mod/example").has_value());
            const auto saved{
                config::document::parse_file((root / "mod.toml").string())};
            expect(static_cast<bool>(saved));
            if (saved) {
                expect(saved->get_string("name", "") == "file");
                expect(!saved->contains("added"));
            }

            expect(store.clear_document("mod/example").has_value());
            auto cleared{store.module("mod/example")};
            expect(static_cast<bool>(cleared));
            if (cleared) {
                expect(cleared->get_string("name", "") == "file");
                expect(cleared->get_int64("kept", 0) == 7);
                expect(!cleared->contains("added"));
            }
            expect(store.clear_document("mod/missing").has_value());
            expect(
                !store.apply_document("bad namespace", *document).has_value());
        };

    "config/apply_document preserves unsaved user layer changes"_test = [] {
        const auto root{make_temp_dir()};
        write_text_file(root / "mod.toml", "kept = 7\n");
        config::store store;
        expect(static_cast<bool>(store.mount(
            {.name = "mod/example", .path = (root / "mod.toml").string()})));
        expect(static_cast<bool>(store.load_all()));
        expect(store.set_int64("mod/example", "edited", 9).has_value());
        expect(store.dirty("mod/example"));

        auto document{config::document::parse_text("overlay = 3\n")};
        expect(static_cast<bool>(document));
        if (!document) {
            return;
        }
        expect(store.apply_document("mod/example", *document).has_value());
        expect(store.dirty("mod/example"));
        expect(store.save_all().has_value());
        const auto saved{
            config::document::parse_file((root / "mod.toml").string())};
        expect(static_cast<bool>(saved));
        if (saved) {
            expect(saved->get_int64("edited", 0) == 9);
            expect(!saved->contains("overlay"));
        }
        expect(!store.dirty("mod/example"));

        expect(store.set_int64("mod/example", "edited", 11).has_value());
        expect(store.dirty("mod/example"));
        expect(store.clear_document("mod/example").has_value());
        expect(store.dirty("mod/example"));
        expect(store.save_all().has_value());
        const auto cleared{
            config::document::parse_file((root / "mod.toml").string())};
        expect(static_cast<bool>(cleared));
        if (cleared) {
            expect(cleared->get_int64("edited", 0) == 11);
        }
    };
};

} // namespace
