// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// Resource-pack composition: the archive is the pack's wire identity, so the
// tests here are about identity rather than about archive shape. Composition
// must produce byte-identical output for equal layer content regardless of the
// order a container enumerated its entries or the order layers were declared in
// for equal-priority input; it must reject unsafe, oversized and vanilla-owned
// input with an error that names the offending path or key; and merging must be
// last-layer-wins with a recorded override count, because an operator needs to
// know when two packs translate one key differently.

#include <refrain/data/resource_pack.hpp>
#include <refrain/data/vfs.hpp>

#include <boost/ut.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

// Explicit using-declarations instead of `using namespace boost::ut;`: the test
// framework defines a type named `override`, which would collide with the
// virt-specifier in the pack subclass below.
using boost::ut::expect;
using boost::ut::operators::operator/;
using boost::ut::suite;
using namespace boost::ut::literals;

namespace rp = refrain::data;

using refrain::data::pack;
using refrain::data::pack_file_info;
using refrain::data::pack_format;

/// A pack whose files are a map, so the enumeration order handed to
/// composition is key-byte order and the test controls the entry list
/// independently of insertion order.
class map_pack final : public pack {
  public:
    map_pack(std::string label,
             std::vector<std::pair<std::string, std::string>> files)
        : label_{std::move(label)} {
        for (auto &[path, text] : files) {
            const auto size{static_cast<std::uint64_t>(text.size())};
            stored_.emplace(path, text);
            infos_.push_back(pack_file_info{.path = path, .size = size});
        }
        std::sort(infos_.begin(), infos_.end(),
                  [](const pack_file_info &a, const pack_file_info &b) {
                      return a.path < b.path;
                  });
    }

    /// Reverse the stored entry order, emulating a container that enumerated
    /// its files differently; composition must not notice.
    void scramble() { std::reverse(infos_.begin(), infos_.end()); }

    /// Report a size other than the stored length, so a declared size cannot be
    /// trusted as the bound check.
    void declare_size(std::string_view path, std::uint64_t size) {
        for (auto &info : infos_) {
            if (info.path == path) {
                info.size = size;
            }
        }
    }

    [[nodiscard]] auto format() const noexcept -> pack_format override {
        return pack_format::memory;
    }
    [[nodiscard]] auto label() const noexcept -> std::string_view override {
        return label_;
    }
    [[nodiscard]] auto file_count() const noexcept -> std::size_t override {
        return infos_.size();
    }
    [[nodiscard]] auto entries() const noexcept
        -> std::span<const pack_file_info> override {
        return infos_;
    }
    [[nodiscard]] auto find(std::string_view path) const noexcept
        -> const pack_file_info * override {
        const auto match{std::find_if(infos_.begin(), infos_.end(),
                                      [path](const pack_file_info &entry) {
                                          return entry.path == path;
                                      })};
        return match == infos_.end() ? nullptr : &*match;
    }
    [[nodiscard]] auto read(std::string_view path) const
        -> refrain::result<std::vector<std::byte>> override {
        const auto found{stored_.find(std::string{path})};
        if (found == stored_.end()) {
            return std::unexpected{refrain::make_error(
                refrain::error_code::not_found, "no such entry")};
        }
        const auto bytes{std::as_bytes(
            std::span<const char>{found->second.data(), found->second.size()})};
        return std::vector<std::byte>{bytes.begin(), bytes.end()};
    }

  private:
    std::string label_;
    std::map<std::string, std::string> stored_{};
    std::vector<pack_file_info> infos_{};
};

/// A pack whose read always fails: a layer that cannot deliver a listed entry
/// must abort composition rather than ship a silently shortened pack.
class broken_pack final : public pack {
  public:
    explicit broken_pack(std::vector<std::string> paths) {
        for (const auto &path : paths) {
            infos_.push_back(pack_file_info{.path = path, .size = 16U});
        }
    }

    [[nodiscard]] auto format() const noexcept -> pack_format override {
        return pack_format::zip;
    }
    [[nodiscard]] auto label() const noexcept -> std::string_view override {
        return "broken";
    }
    [[nodiscard]] auto file_count() const noexcept -> std::size_t override {
        return infos_.size();
    }
    [[nodiscard]] auto entries() const noexcept
        -> std::span<const pack_file_info> override {
        return infos_;
    }
    [[nodiscard]] auto find(std::string_view path) const noexcept
        -> const pack_file_info * override {
        const auto match{std::find_if(infos_.begin(), infos_.end(),
                                      [path](const pack_file_info &entry) {
                                          return entry.path == path;
                                      })};
        return match == infos_.end() ? nullptr : &*match;
    }
    [[nodiscard]] auto read(std::string_view) const
        -> refrain::result<std::vector<std::byte>> override {
        return std::unexpected{refrain::make_error(
            refrain::error_code::parse_error, "corrupt container")};
    }

  private:
    std::vector<pack_file_info> infos_{};
};

[[nodiscard]] auto
table(std::initializer_list<std::pair<std::string, std::string>> entries)
    -> std::string {
    std::string out{"{"};
    bool first{true};
    for (const auto &[key, text] : entries) {
        if (!first) {
            out += ',';
        }
        first = false;
        out += '"';
        out += key;
        out += "\":\"";
        out += text;
        out += '"';
    }
    out += '}';
    return out;
}

[[nodiscard]] auto language_path(std::string_view ns, std::string_view locale)
    -> std::string {
    return std::string{"assets/"} + std::string{ns} + "/lang/" +
           std::string{locale} + ".json";
}

/// Compose one builtin layer plus one mod layer with a single key each, the
/// smallest shape that exercises merge and manifest synthesis.
[[nodiscard]] auto compose_two_layers(rp::resource_pack_options &options)
    -> refrain::result<rp::composed_resource_pack> {
    return rp::compose_resource_pack(options);
}

suite<"data/resource-pack"> resource_pack_tests = [] {
    "locale and key predicates accept the shapes clients form"_test = [] {
        expect(rp::is_valid_locale("en_us"));
        expect(rp::is_valid_locale("es_ar"));
        expect(rp::is_valid_locale("zh_hant_cn"));
        expect(not rp::is_valid_locale("en"));
        expect(not rp::is_valid_locale("en-US"));
        expect(not rp::is_valid_locale("EN_us"));
        expect(not rp::is_valid_locale("eN_us"));
        expect(not rp::is_valid_locale("en_US"));
        expect(not rp::is_valid_locale("zh_Hant_cn"));
        expect(not rp::is_valid_locale("en_us_extra_long_suffix"));
        expect(not rp::is_valid_locale(""));
        expect(not rp::is_valid_locale("en_"));
        expect(not rp::is_valid_locale("_us"));

        expect(rp::is_valid_message_key("refrain.login.rate_limited"));
        expect(rp::is_valid_message_key("death.attack.explosion"));
        expect(rp::is_valid_message_key("a.b_c-d.1"));
        // A single segment can never be produced by a dotted lookup and a
        // key with no dot is not addressable by the client.
        expect(not rp::is_valid_message_key("single"));
        expect(not rp::is_valid_message_key(""));
        expect(not rp::is_valid_message_key("a."));
        expect(not rp::is_valid_message_key(".a"));
        expect(not rp::is_valid_message_key("a..b"));
        expect(not rp::is_valid_message_key("a.b c"));
        expect(not rp::is_valid_message_key("a.b$craft"));
    };

    "language path predicate matches only table paths"_test = [] {
        expect(rp::is_language_table_path("assets/refrain/lang/en_us.json"));
        expect(rp::is_language_table_path("assets/minecraft/lang/en_us.json"));
        // The client requests exactly these names, so anything else is a file
        // entry and not merged as a table.
        expect(not rp::is_language_table_path("assets/refrain/lang/en_us.txt"));
        expect(
            not rp::is_language_table_path("assets/refrain/langs/en_us.json"));
        expect(not rp::is_language_table_path("assets/lang/en_us.json"));
        expect(not rp::is_language_table_path("data/refrain/lang/en_us.json"));
        expect(not rp::is_language_table_path("assets//lang/en_us.json"));
        expect(
            not rp::is_language_table_path("assets/Refrain/lang/en_us.json"));
    };

    "language table parses a flat string object"_test = [] {
        auto parsed{rp::parse_language_table(
            table({{"refrain.a.b", "Alpha"}, {"refrain.c.d", "Gamma"}}),
            "assets/refrain/lang/en_us.json", "builtin")};
        expect(parsed.has_value());
        expect(parsed->size() == 2U);
        expect(parsed->entries()[0].key == "refrain.a.b");
        // Key-byte order is what makes serialisation reproducible.
        expect(parsed->entries()[1].key == "refrain.c.d");
        expect(parsed->find("refrain.a.b") != nullptr);
        expect(parsed->find("refrain.missing") == nullptr);
    };

    "language table rejects malformed documents"_test = [] {
        expect(
            not rp::parse_language_table("not json", "p", "layer").has_value());
        expect(not rp::parse_language_table("[1,2]", "p", "layer").has_value());
        expect(
            not rp::parse_language_table("\"text\"", "p", "layer").has_value());
        // A nested value is not a translatable string; a client lookup would
        // render an object.
        expect(
            not rp::parse_language_table(R"({"a.b":{"c":"d"}})", "p", "layer")
                    .has_value());
        expect(not rp::parse_language_table(R"({"a.b":42})", "p", "layer")
                       .has_value());
        expect(not rp::parse_language_table(R"({"a.b":null})", "p", "layer")
                       .has_value());
        expect(not rp::parse_language_table(R"({"a b":"x"})", "p", "layer")
                       .has_value());
        expect(not rp::parse_language_table(R"({"single":"x"})", "p", "layer")
                       .has_value());
        expect(not rp::parse_language_table("{}", "p", "layer").has_value());
    };

    "language table rejects duplicate keys after escape normalisation"_test =
        [] {
            const auto repeated{rp::parse_language_table(
                R"({"refrain.a":"one","refrain.a":"two"})", "p", "layer")};
            expect(not repeated.has_value());
            if (repeated) {
                return;
            }
            expect(repeated.error().message.find("layer") != std::string::npos);
            expect(repeated.error().message.find("\"p\"") != std::string::npos);
            expect(repeated.error().message.find("refrain.a") !=
                   std::string::npos);
            expect(repeated.error().message.find("repeats") !=
                   std::string::npos);

            // Two spellings of one key decode to the same message key.
            const auto escaped{rp::parse_language_table(
                R"({"refrain.a":"one","refrain.\u0061":"two"})", "p", "layer")};
            expect(not escaped.has_value());
            if (!escaped) {
                expect(escaped.error().message.find("repeats") !=
                       std::string::npos);
                expect(escaped.error().message.find("\"p\"") !=
                       std::string::npos);
            }
        };

    "language table bounds size, entries, key and text"_test = [] {
        // Bounds are checked against the caps the header publishes, so a
        // raised cap cannot leave an unchecked path.
        const std::string huge(rp::max_language_bytes + 1U, 'a');
        expect(not rp::parse_language_table(huge, "p", "layer").has_value());

        std::string many;
        many += '{';
        for (std::size_t index{}; index <= rp::max_language_entries; ++index) {
            if (index != 0U) {
                many += ',';
            }
            many += R"("a.b)" + std::to_string(index) + R"(":")";
            many += 'x';
            many += '"';
        }
        many += '}';
        expect(not rp::parse_language_table(many, "p", "layer").has_value());

        const std::string long_key(rp::max_message_key_bytes + 1U, 'a');
        expect(not rp::parse_language_table(R"({")" + long_key + R"(.b":"x"})",
                                            "p", "layer"));

        const std::string long_text(rp::max_message_text_bytes + 1U, 'x');
        expect(not rp::parse_language_table(table({{"a.b", long_text}}), "p",
                                            "layer"));

        // Invalid UTF-8 would reach a client as mojibake it cannot fix.
        expect(
            not rp::parse_language_table(table({{"a.b", std::string{"bad\x80"
                                                                    "byte"}}}),
                                         "p", "layer"));
    };

    "language table reports a bounded diagnostic list"_test = [] {
        rp::language_diagnostics problems{};
        std::string body;
        body += '{';
        for (std::size_t index{};
             index < rp::language_diagnostics::max_reported + 4U; ++index) {
            if (index != 0U) {
                body += ',';
            }
            body += R"("bad key )";
            body += std::to_string(index);
            body += R"(":")";
            body += "x";
            body += '"';
        }
        body += '}';
        const auto parsed{rp::parse_language_table(
            body, "assets/refrain/lang/en_us.json", "mod-x", &problems)};
        expect(not parsed.has_value());
        expect(problems.total() > rp::language_diagnostics::max_reported);
        expect(problems.problems().size() ==
               rp::language_diagnostics::max_reported);
        // Each problem names where it came from, which is what lets an operator
        // fix the layer without rerunning the build.
        expect(problems.problems().front().layer == "mod-x");
        expect(problems.problems().front().path ==
               "assets/refrain/lang/en_us.json");
    };

    "language diagnostics cap and sanitize the offending key"_test = [] {
        rp::language_diagnostics problems{};
        // A long key is truncated to the message-key cap and control bytes
        // are replaced, so a diagnostic line cannot be split or flooded by an
        // untrusted table.
        const std::string key =
            std::string{"a.b"} + std::string(rp::max_message_key_bytes, 'k');
        const auto parsed{rp::parse_language_table("{\"" + key + "\":7}", "p",
                                                   "layer", &problems)};
        expect(not parsed.has_value());
        expect(problems.problems().size() >= 1U);
        for (const auto &problem : problems.problems()) {
            expect(problem.key.size() <= rp::max_message_key_bytes);
        }
        expect(parsed.error().message.size() < 2U * rp::max_message_key_bytes);

        rp::language_diagnostics control{};
        const auto parsed_control{rp::parse_language_table(
            "{\"a.b\\u0007c\":\"x\"}", "p", "layer", &control)};
        expect(not parsed_control.has_value());
        expect(control.problems().size() >= 1U);
        for (const auto &problem : control.problems()) {
            expect(problem.key.find('\a') == std::string::npos);
        }
        expect(parsed_control.error().message.find('\a') == std::string::npos);
    };

    "merge is last-layer-wins and counts overrides"_test = [] {
        const auto base{rp::parse_language_table(
            table({{"refrain.a", "Base A"}, {"refrain.b", "Base B"}}), "p1",
            "builtin")};
        const auto over{rp::parse_language_table(
            table({{"refrain.a", "Mod A"}}), "p2", "mod")};
        expect(base.has_value() && over.has_value());
        rp::language_table merged{};
        std::array layers{&*base, &*over};
        const auto overrides{rp::merge_language_tables(layers, merged)};
        expect(overrides.has_value());
        expect(*overrides == 1U);
        expect(merged.size() == 2U);
        const auto *found{merged.find("refrain.a")};
        expect(found != nullptr);
        expect(found->text == "Mod A");
        expect(merged.find("refrain.b") != nullptr);
        expect(merged.find("refrain.b")->text == "Base B");
    };

    "merge order decides the winner, not hash order"_test = [] {
        const auto first{rp::parse_language_table(table({{"refrain.a", "One"}}),
                                                  "p1", "one")};
        const auto second{rp::parse_language_table(
            table({{"refrain.a", "Two"}}), "p2", "two")};
        expect(first.has_value() && second.has_value());
        rp::language_table forward{};
        rp::language_table reverse{};
        std::array forward_layers{&*first, &*second};
        std::array reverse_layers{&*second, &*first};
        static_cast<void>(rp::merge_language_tables(forward_layers, forward));
        static_cast<void>(rp::merge_language_tables(reverse_layers, reverse));
        expect(forward.find("refrain.a")->text == "Two");
        expect(reverse.find("refrain.a")->text == "One");
        expect(forward == forward);
        expect(not(forward == reverse));
    };

    "composition is independent of entry enumeration order"_test = [] {
        const std::vector<std::pair<std::string, std::string>> files{
            {language_path("refrain", "en_us"),
             table({{"refrain.a", "A"}, {"refrain.b", "B"}})},
            {language_path("refrain", "es_ar"), table({{"refrain.a", "a"}})},
            {"assets/refrain/icon.png", std::string{"\x89PNG\r\n\x1a\nfake"}},
            {"pack.mcmeta", R"({"pack":{"pack_format":1}})"},
        };
        map_pack forward{"builtin", files};
        map_pack scrambled{"builtin", files};
        scrambled.scramble();
        rp::resource_pack_options a{};
        a.layers.push_back(
            rp::resource_pack_layer{&forward, "builtin", {}, {}});
        rp::resource_pack_options b{};
        b.layers.push_back(
            rp::resource_pack_layer{&scrambled, "builtin", {}, {}});
        const auto first{rp::compose_resource_pack(a)};
        const auto second{rp::compose_resource_pack(b)};
        expect(first.has_value() && second.has_value());
        expect(std::ranges::equal(first->bytes(), second->bytes()));
        expect(first->hash() == second->hash());
    };

    "composition repeats byte-identical archives across rebuilds"_test = [] {
        map_pack builtin{
            "builtin",
            {{language_path("refrain", "en_us"), table({{"refrain.a", "A"}})}}};
        map_pack mod{
            "mod",
            {{language_path("refrain", "en_us"), table({{"refrain.b", "B"}})},
             {"assets/refrain/font/alt.png", std::string{"png"}}}};
        rp::resource_pack_options options{};
        options.layers.push_back(
            rp::resource_pack_layer{&builtin, "builtin", {}, {}});
        options.layers.push_back(rp::resource_pack_layer{&mod, "mod", {}, {}});
        options.description = "Refrain server resources";
        const auto first{rp::compose_resource_pack(options)};
        const auto second{rp::compose_resource_pack(options)};
        const auto third{rp::compose_resource_pack(options)};
        expect(first.has_value() && second.has_value() && third.has_value());
        expect(std::ranges::equal(first->bytes(), second->bytes()));
        expect(std::ranges::equal(second->bytes(), third->bytes()));
        expect(first->hash() == third->hash());
        // The hash is over the delivered bytes, so it must equal an
        // independent digest of exactly what the client would fetch.
        expect(first->hash() == rp::resource_pack_hash(first->bytes()));
        expect(first->hash().size() == 40U);
        expect(std::ranges::all_of(first->hash(), [](char character) {
            return (character >= '0' && character <= '9') ||
                   (character >= 'a' && character <= 'f');
        }));
        // A content change moves the identity; an identical rebuild must
        // not, and that asymmetry is what the push/pop lifecycle relies on.
        map_pack changed{"mod",
                         {{language_path("refrain", "en_us"),
                           table({{"refrain.b", "Changed"}})}}};
        rp::resource_pack_options other{};
        other.layers.push_back(
            rp::resource_pack_layer{&builtin, "builtin", {}, {}});
        other.layers.push_back(
            rp::resource_pack_layer{&changed, "mod", {}, {}});
        const auto rebuilt{rp::compose_resource_pack(other)};
        expect(rebuilt.has_value());
        expect(rebuilt->hash() != first->hash());
    };

    "composition merges tables across layers per locale"_test = [] {
        map_pack builtin{
            "builtin",
            {{language_path("refrain", "en_us"),
              table({{"refrain.a", "Base A"}, {"refrain.keep", "Kept"}})},
             {language_path("refrain", "de_de"),
              table({{"refrain.a", "Basis A"}})}}};
        map_pack mod{
            "mod",
            {{language_path("refrain", "en_us"),
              table({{"refrain.a", "Mod A"}, {"refrain.new", "New"}})}}};
        rp::resource_pack_options options{};
        options.layers.push_back(
            rp::resource_pack_layer{&builtin, "builtin", {}, {}});
        options.layers.push_back(rp::resource_pack_layer{&mod, "mod", {}, {}});
        rp::resource_pack_report report{};
        const auto composed{rp::compose_resource_pack(options, report)};
        expect(composed.has_value());
        expect(composed->locales() ==
               std::vector<std::string>{"de_de", "en_us"});
        expect(composed->namespaces() == std::vector<std::string>{"refrain"});
        expect(report.languages.size() == 2U);
        // Delivered order is namespace then locale, so the report can be
        // read without sorting it.
        expect(report.languages[0].locale == "de_de");
        expect(report.languages[1].locale == "en_us");
        const auto &english{report.languages[1].table};
        expect(english.find("refrain.a") != nullptr);
        expect(english.find("refrain.a")->text == "Mod A");
        expect(english.find("refrain.keep")->text == "Kept");
        expect(english.find("refrain.new")->text == "New");
        expect(report.languages[1].overridden == 1U);
        expect(report.languages[0].overridden == 0U);
        expect(composed->message_count() == 4U);
    };

    "composition never emits data trees or a layer manifest"_test = [] {
        map_pack builtin{
            "builtin",
            {{language_path("refrain", "en_us"), table({{"a.b", "x"}})},
             {"data/refrain/recipe/thing.json", R"({})"},
             {"data/minecraft/lang/en_us.json", R"({"a.b":"x"})"},
             {"pack.mcmeta", R"({"pack":{"pack_format":97}})"},
             {"pack.png", std::string{"\x89png"}}}};
        rp::resource_pack_options options{};
        options.layers.push_back(
            rp::resource_pack_layer{&builtin, "builtin", {}, {}});
        rp::resource_pack_report report{};
        const auto composed{rp::compose_resource_pack(options, report)};
        expect(composed.has_value());
        for (const auto &path : report.files) {
            expect(not path.starts_with("data/"));
        }
        expect(report.ignored >= 3U);
        // Exactly one manifest survives: the synthesised one, which names
        // the resolved format rather than a layer's own identity, so a
        // layer's `pack.mcmeta` is never the delivered bytes.
        expect(std::count(report.files.begin(), report.files.end(),
                          "pack.mcmeta") == 1);
        // The surviving manifest is synthesised from the options, not from
        // any layer: changing only the declared format or description moves
        // the identity, which proves both reach the delivered bytes and
        // that a layer's own manifest is not what ships.
        rp::resource_pack_options other{};
        other.layers.push_back(
            rp::resource_pack_layer{&builtin, "builtin", {}, {}});
        other.pack_format = 29;
        const auto format_changed{rp::compose_resource_pack(other)};
        expect(format_changed.has_value());
        expect(format_changed->hash() != composed->hash());
        rp::resource_pack_options described{};
        described.layers.push_back(
            rp::resource_pack_layer{&builtin, "builtin", {}, {}});
        described.description = "Refrain server resources";
        const auto described_pack{rp::compose_resource_pack(described)};
        expect(described_pack.has_value());
        expect(described_pack->hash() != composed->hash());
    };

    "composition rejects a layer shipping vanilla language"_test = [] {
        map_pack offender{
            "mod",
            {{language_path("minecraft", "en_us"),
              table({{"death.attack.explosion", "Taken over"}})},
             {language_path("refrain", "en_us"), table({{"refrain.a", "A"}})}}};
        rp::resource_pack_options options{};
        options.layers.push_back(
            rp::resource_pack_layer{&offender, "mod", {}, {}});
        const auto composed{rp::compose_resource_pack(options)};
        // Vanilla language files are the client's own; redistributing them
        // is not allowed, so this must fail rather than be filtered.
        expect(not composed.has_value());
        expect(composed.error().message.find("minecraft/lang") !=
               std::string::npos);
        expect(composed.error().message.find("mod") != std::string::npos);
    };

    "exclusion drops a vanilla layer before it can fail"_test = [] {
        map_pack builtin{
            "builtin",
            {{language_path("minecraft", "en_us"), R"({"a.b":"c"})"},
             {language_path("refrain", "en_us"), table({{"refrain.a", "A"}})},
             {"assets/minecraft/sounds/note.ogg", std::string{"ogg"}}}};
        rp::resource_pack_options options{};
        options.layers.push_back(rp::resource_pack_layer{
            &builtin, "builtin", {}, {rp::vanilla_language_prefix}});
        rp::resource_pack_report report{};
        const auto composed{rp::compose_resource_pack(options, report)};
        // The vanilla lang prefix is excluded by policy, which is the
        // documented way a first-party layer may mount a tree that still
        // contains vanilla files; other vanilla asset paths are delivered
        // normally.
        expect(composed.has_value());
        expect(report.excluded == 1U);
        for (const auto &language : report.languages) {
            expect(language.namespace_part != "minecraft");
        }
    };

    "prefix presents a nested mod tree at archive root"_test = [] {
        map_pack bundle{"mod-bundle",
                        {{"mods/example/assets/example/lang/en_us.json",
                          table({{"example.hello", "Hi"}})},
                         {"mods/example/pack.mcmeta", R"({"pack":{}})"},
                         {"docs/readme.md", std::string{"not an asset"}}}};
        rp::resource_pack_options options{};
        options.layers.push_back(rp::resource_pack_layer{
            &bundle, "mod-bundle", "mods/example/", {}});
        rp::resource_pack_report report{};
        const auto composed{rp::compose_resource_pack(options, report)};
        expect(composed.has_value());
        const bool delivered{report.files.end() !=
                             std::find(report.files.begin(), report.files.end(),
                                       "assets/example/lang/en_us.json")};
        expect(delivered);
        // Files outside the prefix contribute nothing but are counted, and
        // the prefix's own manifest is dropped because the composed pack
        // owns the single manifest: exactly two ignored entries here.
        expect(report.ignored == 2U);
        expect(report.languages.size() == 1U);
        expect(report.languages[0].namespace_part == "example");
    };

    "composition rejects path traversal and unsafe names"_test = [] {
        const std::vector<std::string> unsafe{
            "assets/refrain/lang/../../escape.json",
            "assets/../refrain/lang/en_us.json",
            "../../assets/refrain/lang/en_us.json",
            "assets/refrain/lang/en_us.json/..",
            "/assets/refrain/lang/en_us.json",
            "assets\\refrain\\lang\\en_us.json",
            "assets/refrain/lang/./en_us.json",
        };
        for (const auto &path : unsafe) {
            map_pack layer{"mod", {{path, table({{"a.b", "x"}})}}};
            rp::resource_pack_options options{};
            options.layers.push_back(
                rp::resource_pack_layer{&layer, "mod", {}, {}});
            const auto composed{rp::compose_resource_pack(options)};
            expect(not composed) << "accepted unsafe path " << path;
            if (!composed) {
                expect(composed.error().message.find(path) !=
                       std::string::npos);
            }
        }
    };

    "composition rejects an invalid namespace or locale"_test = [] {
        // A namespace is lowercase `[a-z0-9_.-]`, so an uppercase or spaced
        // segment can never be addressed by a client lookup.
        // A namespace is checked for every asset path, not only for tables.
        const std::vector<std::string> bad_namespace{
            "assets/Refrain/lang/en_us.json", "assets/re fray/lang/en_us.json",
            "assets/re:frain/lang/en_us.json", "assets/Refrain/textures/a.png",
            "assets/re:frain/textures/a.png"};
        for (const auto &path : bad_namespace) {
            map_pack layer{"mod", {{path, table({{"a.b", "x"}})}}};
            rp::resource_pack_options options{};
            options.layers.push_back(
                rp::resource_pack_layer{&layer, "mod", {}, {}});
            const auto composed{rp::compose_resource_pack(options)};
            expect(not composed) << "accepted namespace from " << path;
        }
        // The file name is a locale, and a table the client cannot request
        // is dead weight in every download. A file in `lang/` is treated as
        // a table, so its name must be a locale the client can request;
        // elsewhere in the tree the same name is an ordinary asset and must
        // pass.
        const std::vector<std::string> bad_locale{
            "assets/refrain/lang/EN_us.json",
            "assets/refrain/lang/eN_us.json",
            "assets/refrain/lang/en_US.json",
            "assets/refrain/lang/en-us.json",
            "assets/refrain/lang/en.json",
            "assets/refrain/lang/.json",
            "assets/refrain/lang/en_.json",
            "assets/refrain/lang/nested/en_us.json",
            "assets/refrain/lang/en_us.txt"};
        for (const auto &path : bad_locale) {
            map_pack layer{"mod", {{path, table({{"a.b", "x"}})}}};
            rp::resource_pack_options options{};
            options.layers.push_back(
                rp::resource_pack_layer{&layer, "mod", {}, {}});
            const auto composed{rp::compose_resource_pack(options)};
            expect(not composed) << "accepted locale from " << path;
        }
        // The rule is scoped to the language directory: the same file name
        // elsewhere in the tree is an ordinary asset and must ship, so a
        // font or model called `EN_us.json` is not rejected.
        map_pack ordinary{"mod",
                          {{"assets/refrain/font/EN_us.json", R"({"a":1})"}}};
        rp::resource_pack_options ordinary_options{};
        ordinary_options.layers.push_back(
            rp::resource_pack_layer{&ordinary, "mod", {}, {}});
        expect(rp::compose_resource_pack(ordinary_options).has_value());
    };

    "composition rejects a malformed table inside a layer"_test = [] {
        const auto path{language_path("refrain", "en_us")};
        map_pack layer{"mod", {{path, "{\"a.b\": "}}};
        rp::resource_pack_options options{};
        options.layers.push_back(
            rp::resource_pack_layer{&layer, "mod", {}, {}});
        const auto composed{rp::compose_resource_pack(options)};
        // A partially loaded table shows untranslated text with no way to
        // tell why, so composition aborts instead of skipping it.
        expect(not composed.has_value());
        expect(composed.error().message.find("mod") != std::string::npos);
        expect(composed.error().message.find(path) != std::string::npos);
    };

    "composition rejects duplicate keys naming the layer and path"_test = [] {
        const auto path{language_path("refrain", "en_us")};
        map_pack layer{"mod",
                       {{path, R"({"refrain.a":"one","refrain.a":"two"})"}}};
        rp::resource_pack_options options{};
        options.layers.push_back(
            rp::resource_pack_layer{&layer, "mod", {}, {}});
        const auto composed{rp::compose_resource_pack(options)};
        expect(not composed.has_value());
        if (composed) {
            return;
        }
        expect(composed.error().message.find("mod") != std::string::npos);
        expect(composed.error().message.find(path) != std::string::npos);
        expect(composed.error().message.find("repeats") != std::string::npos);
    };

    "composition enforces the content and archive budget"_test = [] {
        const std::string filler(64U * 1024U, 'x');
        std::vector<std::pair<std::string, std::string>> files;
        for (std::size_t index{}; index < 8U; ++index) {
            files.emplace_back("assets/refrain/textures/item/thing" +
                                   std::to_string(index) + ".png",
                               filler);
        }
        map_pack layer{"mod", files};
        rp::resource_pack_options tight{};
        tight.layers.push_back(rp::resource_pack_layer{&layer, "mod", {}, {}});
        tight.max_content_bytes = 128U * 1024U;
        const auto over{rp::compose_resource_pack(tight)};
        expect(not over);
        expect(over.error().message.find("byte limit") != std::string::npos);
        // The same input under a roomy budget succeeds, which shows the
        // rejection came from the bound and not from the paths.
        rp::resource_pack_options loose{};
        loose.layers.push_back(rp::resource_pack_layer{&layer, "mod", {}, {}});
        loose.max_content_bytes = 16U * 1024U * 1024U;
        const auto ok{rp::compose_resource_pack(loose)};
        expect(ok.has_value());
        expect(ok->bytes().size() < 16U * 1024U * 1024U);
        rp::resource_pack_options tiny_archive{};
        tiny_archive.layers.push_back(
            rp::resource_pack_layer{&layer, "mod", {}, {}});
        tiny_archive.max_content_bytes = 16U * 1024U * 1024U;
        tiny_archive.max_archive_bytes = 64U;
        expect(not rp::compose_resource_pack(tiny_archive).has_value());
    };

    "composition rejects one oversized file"_test = [] {
        // The declared size is checked before the file is read, so a single
        // texture cannot make the server allocate past its own bound.
        map_pack layer{
            "mod", {{"assets/refrain/textures/big.png", std::string{"small"}}}};
        layer.declare_size("assets/refrain/textures/big.png",
                           rp::max_resource_pack_file_bytes + 1U);
        rp::resource_pack_options options{};
        options.layers.push_back(
            rp::resource_pack_layer{&layer, "mod", {}, {}});
        const auto composed{rp::compose_resource_pack(options)};
        expect(not composed.has_value());
        expect(composed.error().message.find("per-file limit") !=
               std::string::npos);
    };

    "composition rejects an oversized language table"_test = [] {
        const auto path{language_path("refrain", "en_us")};
        map_pack layer{"mod",
                       {{path, std::string(rp::max_language_bytes + 1U, 'x')}}};
        layer.declare_size(path.c_str(), rp::max_language_bytes + 1U);
        rp::resource_pack_options options{};
        options.layers.push_back(
            rp::resource_pack_layer{&layer, "mod", {}, {}});
        const auto composed{rp::compose_resource_pack(options)};
        expect(not composed.has_value());
        expect(composed.error().message.find("language limit") !=
               std::string::npos);
        if (!composed) {
            expect(composed.error().message.find(path) != std::string::npos);
        }
    };

    "composition rejects bad options before reading"_test = [] {
        rp::resource_pack_options empty{};
        expect(not rp::compose_resource_pack(empty).has_value());

        map_pack layer{
            "mod",
            {{language_path("refrain", "en_us"), table({{"a.b", "x"}})}}};
        rp::resource_pack_options null_source{};
        null_source.layers.push_back(
            rp::resource_pack_layer{nullptr, "ghost", {}, {}});
        expect(not rp::compose_resource_pack(null_source).has_value());

        rp::resource_pack_options mounted_twice{};
        mounted_twice.layers.push_back(
            rp::resource_pack_layer{&layer, "a", {}, {}});
        mounted_twice.layers.push_back(
            rp::resource_pack_layer{&layer, "b", {}, {}});
        expect(not rp::compose_resource_pack(mounted_twice).has_value());

        rp::resource_pack_options bad_format{};
        bad_format.layers.push_back(
            rp::resource_pack_layer{&layer, "a", {}, {}});
        bad_format.pack_format = 0;
        expect(not rp::compose_resource_pack(bad_format).has_value());

        rp::resource_pack_options bad_range{};
        bad_range.layers.push_back(
            rp::resource_pack_layer{&layer, "a", {}, {}});
        bad_range.min_format = 10;
        bad_range.max_format = 5;
        expect(not rp::compose_resource_pack(bad_range).has_value());

        rp::resource_pack_options bad_range_missing_max{};
        bad_range_missing_max.layers.push_back(
            rp::resource_pack_layer{&layer, "a", {}, {}});
        bad_range_missing_max.min_format = 10;
        expect(
            not rp::compose_resource_pack(bad_range_missing_max).has_value());

        rp::resource_pack_options bad_range_missing_min{};
        bad_range_missing_min.layers.push_back(
            rp::resource_pack_layer{&layer, "a", {}, {}});
        bad_range_missing_min.max_format = 10;
        expect(
            not rp::compose_resource_pack(bad_range_missing_min).has_value());

        rp::resource_pack_options long_description{};
        long_description.layers.push_back(
            rp::resource_pack_layer{&layer, "a", {}, {}});
        long_description.description =
            std::string(rp::max_pack_description_bytes + 1U, 'd');
        expect(not rp::compose_resource_pack(long_description).has_value());
    };

    "composition surfaces a read failure instead of a short pack"_test = [] {
        broken_pack layer{{language_path("refrain", "en_us")}};
        rp::resource_pack_options options{};
        options.layers.push_back(
            rp::resource_pack_layer{&layer, "broken", {}, {}});
        const auto composed{rp::compose_resource_pack(options)};
        expect(not composed.has_value());
        expect(composed.error().message.find("broken") != std::string::npos);
        expect(composed.error().message.find("read") != std::string::npos);
    };

    "hash and id are content-derived and reusable"_test = [] {
        const auto bytes{std::as_bytes(std::span<const char>{"refrain", 7})};
        const std::span<const std::byte> view{bytes};
        const auto digest{rp::resource_pack_hash(view)};
        expect(digest.size() == 40U);
        expect(digest == rp::resource_pack_hash(view));
        // Distinct content must not collide at the length the wire carries.
        const auto other{std::as_bytes(std::span<const char>{"refrai", 6})};
        const std::span<const std::byte> other_view{other};
        expect(digest != rp::resource_pack_hash(other_view));
        const auto empty{rp::resource_pack_hash({})};
        expect(empty == rp::resource_pack_hash(std::span<const std::byte>{}));

        const auto id{rp::resource_pack_id("name-space")};
        expect(id == rp::resource_pack_id("name-space"));
        expect(id != rp::resource_pack_id("other-name"));
        // A version-3 (MD5) name UUID: the variant and version nibbles are what
        // let a client treat a republished pack as the same pack.
        expect((id[6] & 0xF0U) == 0x30U);
        expect((id[8] & 0xC0U) == 0x80U);
    };

    "a layer with no deliverable asset composes to an empty pack"_test = [] {
        // A layer holding only undeliverable entries contributes nothing, so
        // the composition carries no archive and no identity: there is no hash
        // to compare and nothing for a client to download.
        map_pack layer{"empty", {{"docs/readme.md", std::string{"text"}}}};
        rp::resource_pack_options options{};
        options.layers.push_back(
            rp::resource_pack_layer{&layer, "empty", {}, {}});
        const auto composed{rp::compose_resource_pack(options)};
        expect(composed.has_value());
        expect(composed->empty());
        expect(composed->hash().empty());
        expect(composed->report().files.empty());
        expect(composed->locales().empty());
        expect(composed->namespaces().empty());
        expect(composed->message_count() == 0U);
    };

    "composition is stable across two distinct layer sets"_test = [] {
        // Guard against the opposite of the determinism bug: an archive
        // whose identity did not move when content moved would let clients
        // keep stale resources forever.
        map_pack a{
            "only",
            {{language_path("refrain", "en_us"), table({{"a.b", "one"}})}}};
        map_pack b{
            "only",
            {{language_path("refrain", "en_us"), table({{"a.b", "two"}})}}};
        rp::resource_pack_options oa{};
        oa.layers.push_back(rp::resource_pack_layer{&a, "only", {}, {}});
        rp::resource_pack_options ob{};
        ob.layers.push_back(rp::resource_pack_layer{&b, "only", {}, {}});
        const auto ca{rp::compose_resource_pack(oa)};
        const auto cb{rp::compose_resource_pack(ob)};
        expect(ca.has_value() && cb.has_value());
        expect(ca->hash() != cb->hash());
        static_cast<void>(compose_two_layers(oa));
    };

    boost::ut::tag("slow") /
        "synthesized entries count toward the ZIP file limit"_test = [] {
        // 65534 layer assets fit the layer-entry check. The merged language
        // table and the manifest are synthesized afterwards, so the total
        // would reach 65536 entries and truncate the ZIP central directory
        // count; composition must reject it.
        std::vector<std::pair<std::string, std::string>> files;
        files.reserve(rp::max_resource_pack_files);
        for (std::size_t index{}; index < rp::max_resource_pack_files - 1U;
             ++index) {
            files.emplace_back(
                "assets/refrain/t/" + std::to_string(index) + ".png", "x");
        }
        files.emplace_back(language_path("refrain", "en_us"),
                           table({{"a.b", "x"}}));
        map_pack layer{"mod", std::move(files)};
        rp::resource_pack_options options{};
        options.layers.push_back(
            rp::resource_pack_layer{&layer, "mod", {}, {}});
        const auto composed{rp::compose_resource_pack(options)};
        expect(not composed.has_value());
        if (!composed) {
            expect(composed.error().message.find("file limit") !=
                   std::string::npos);
        }

        // One fewer layer asset leaves room for the table and the manifest:
        // exactly 65535 entries is the format ceiling and must succeed.
        std::vector<std::pair<std::string, std::string>> fits;
        fits.reserve(rp::max_resource_pack_files);
        for (std::size_t index{}; index < rp::max_resource_pack_files - 2U;
             ++index) {
            fits.emplace_back(
                "assets/refrain/t/" + std::to_string(index) + ".png", "x");
        }
        fits.emplace_back(language_path("refrain", "en_us"),
                          table({{"a.b", "x"}}));
        map_pack roomy_layer{"mod", std::move(fits)};
        rp::resource_pack_options roomy{};
        roomy.layers.push_back(
            rp::resource_pack_layer{&roomy_layer, "mod", {}, {}});
        const auto fits_composed{rp::compose_resource_pack(roomy)};
        expect(fits_composed.has_value());
        if (fits_composed) {
            expect(fits_composed->report().files.size() ==
                   rp::max_resource_pack_files);
        }
    };
};

} // namespace
