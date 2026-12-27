// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/net/base.hpp>

#include <compare>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace refrain::net {

/// Named colors in the vanilla chat palette. The enumerator order follows the
/// palette wire names.
enum class named_text_color : std::uint8_t {
    black,
    dark_blue,
    dark_green,
    dark_aqua,
    dark_red,
    dark_purple,
    gold,
    gray,
    dark_gray,
    blue,
    green,
    aqua,
    red,
    light_purple,
    yellow,
    white,
};

/// A component color: either a palette name or a 24-bit RGB value. Named
/// colors encode as their name; RGB values encode as uppercase `#RRGGBB`.
struct text_color {
    std::variant<named_text_color, std::uint32_t> value{
        named_text_color::white};

    friend auto operator==(const text_color &, const text_color &)
        -> bool = default;
};

struct text_component;

/// A resource location in the vanilla `Identifier` wire form. Parsing follows
/// `Identifier.parse`: a missing or empty namespace defaults to `minecraft`, a
/// path may be empty or contain `/`, `.` and `..` segments and repeated
/// slashes, and both parts use vanilla's ASCII character sets with a non-empty
/// namespace other than `..`. The canonical `namespace:path` form is written.
struct text_identifier {
    std::string namespace_part{};
    std::string path_part{};

    [[nodiscard]] auto to_string() const -> std::string {
        return namespace_part + ":" + path_part;
    }

    /// Parse a vanilla identifier string; invalid syntax is an
    /// `invalid_argument` error.
    [[nodiscard]] static auto parse(std::string_view text)
        -> result<text_identifier>;

    friend auto operator==(const text_identifier &, const text_identifier &)
        -> bool = default;
};

/// Shared immutable nested component with deep value equality. Nested
/// components are shared so decoded trees copy cheaply while remaining
/// immutable; an empty reference means "absent".
class text_component_ref {
  public:
    text_component_ref() = default;
    text_component_ref(const text_component &component);
    text_component_ref(text_component &&component);

    [[nodiscard]] auto has_value() const noexcept -> bool {
        return value_ != nullptr;
    }
    [[nodiscard]] explicit operator bool() const noexcept {
        return has_value();
    }
    [[nodiscard]] auto operator*() const noexcept -> const text_component & {
        return *value_;
    }
    [[nodiscard]] auto operator->() const noexcept -> const text_component * {
        return value_.get();
    }

    friend auto operator==(const text_component_ref &,
                           const text_component_ref &) -> bool;

  private:
    std::shared_ptr<const text_component> value_{};
};

/// One `with` argument of a translatable component: a primitive string,
/// boolean, integer (byte/short/int/long), float or double, or a nested
/// component. Booleans encode as an NBT byte (`1`/`0`); decoding an NBT byte
/// yields the `std::int8_t` alternative, matching the NBT value model. A
/// nested literal component collapses to the string tag and decodes back as
/// the primitive string alternative.
struct text_argument {
    using value_type =
        std::variant<std::string, bool, std::int8_t, std::int16_t, std::int32_t,
                     std::int64_t, float, double, text_component_ref>;

    value_type value{};

    text_argument() = default;
    text_argument(std::string text) : value{std::move(text)} {}
    text_argument(const char *text) : value{std::string{text}} {}
    text_argument(bool flag) : value{flag} {}
    text_argument(std::int8_t number) : value{number} {}
    text_argument(std::int16_t number) : value{number} {}
    text_argument(std::int32_t number) : value{number} {}
    text_argument(std::int64_t number) : value{number} {}
    text_argument(float number) : value{number} {}
    text_argument(double number) : value{number} {}
    text_argument(text_component_ref component) : value{std::move(component)} {}
    text_argument(const text_component &component);
    text_argument(text_component &&component);

    friend auto operator==(const text_argument &, const text_argument &)
        -> bool = default;
};

enum class text_click_action : std::uint8_t {
    open_url,
    open_file,
    run_command,
    suggest_command,
    show_dialog,
    change_page,
    copy_to_clipboard,
    custom,
};

/// A click event. `action` selects which field is meaningful: `url` for
/// `open_url` (an `http` or `https` URI), `command` for
/// `run_command`/`suggest_command`, `dialog` for
/// `show_dialog`, `page` for `change_page`, `value` for `copy_to_clipboard`,
/// and `id` for `custom`. `open_file` is rejected because the protocol does
/// not allow servers to send it; inline dialogs and custom NBT payloads are
/// not modelled and are rejected on decode. Fields belonging to another
/// action must stay at their defaults; encoding rejects non-default values.
struct text_click_event {
    text_click_action action{text_click_action::open_url};
    std::string url{};
    std::string command{};
    std::string value{};
    text_identifier id{};
    text_identifier dialog{};
    std::uint32_t page{0};

    friend auto operator==(const text_click_event &, const text_click_event &)
        -> bool = default;
};

enum class text_hover_action : std::uint8_t {
    show_text,
    show_item,
    show_entity,
};

/// A hover event. `show_text` carries `text`; `show_item` carries `id` and a
/// `count` in 1..99 (empty item component patches only); `show_entity`
/// carries `id`, `entity_uuid` and an optional `name` component. Fields
/// belonging to another action must stay at their defaults; encoding rejects
/// non-default values.
struct text_hover_event {
    text_hover_action action{text_hover_action::show_text};
    text_component_ref text{};
    text_identifier id{};
    std::uint32_t count{1};
    uuid entity_uuid{};
    std::optional<text_component_ref> name{};

    friend auto operator==(const text_hover_event &, const text_hover_event &)
        -> bool = default;
};

/// Component style fields in their network-NBT form. Absent optionals are
/// omitted on encode; a present `false` boolean is encoded explicitly.
struct text_style {
    std::optional<text_color> color{};
    std::optional<std::int32_t> shadow_color{};
    std::optional<bool> bold{};
    std::optional<bool> italic{};
    std::optional<bool> underlined{};
    std::optional<bool> strikethrough{};
    std::optional<bool> obfuscated{};
    std::optional<text_click_event> click_event{};
    std::optional<text_hover_event> hover_event{};
    std::optional<std::string> insertion{};
    std::optional<text_identifier> font{};

    friend auto operator==(const text_style &, const text_style &)
        -> bool = default;
};

/// Translatable component content. `key` is the `translate` field; `fallback`
/// is the fixed template sent for clients missing the key; `with` carries
/// ordered arguments.
struct translatable_content {
    std::string key{};
    std::optional<std::string> fallback{};
    std::vector<text_argument> with{};

    friend auto operator==(const translatable_content &,
                           const translatable_content &) -> bool = default;
};

/// Score component content: a score holder name (or selector source) and an
/// objective name. The name and objective strings are carried without
/// server-side syntax validation; callers must supply valid command/NBT
/// syntax for vanilla clients to resolve them.
struct score_content {
    std::string name{};
    std::string objective{};

    friend auto operator==(const score_content &, const score_content &)
        -> bool = default;
};

/// Selector component content with an optional separator component. The
/// selector string is carried without server-side syntax validation; callers
/// must supply a valid entity selector for vanilla clients to resolve it.
struct selector_content {
    std::string selector{};
    std::optional<text_component_ref> separator{};

    friend auto operator==(const selector_content &, const selector_content &)
        -> bool = default;
};

/// NBT component content. Exactly one data source (`entity`, `block`,
/// `storage`) is set; `interpret` and `plain` cannot both be true. The NBT
/// path, entity selector and block coordinate strings are carried without
/// server-side syntax validation; callers must supply valid command/NBT
/// syntax for vanilla clients to resolve them.
struct nbt_content {
    std::string path{};
    bool interpret{false};
    bool plain{false};
    std::optional<std::string> entity{};
    std::optional<std::string> block{};
    std::optional<text_identifier> storage{};
    std::optional<text_component_ref> separator{};

    friend auto operator==(const nbt_content &, const nbt_content &)
        -> bool = default;
};

/// A text component in its network-NBT form. A plain string component is
/// built with `text` (or `{}` for the empty literal) and keeps the original
/// single-string encoding. At most one content variant may be selected:
/// non-empty `text`, `translatable`, `keybind`, `score`, `selector` or `nbt`;
/// an empty `text` with no other variant is the empty literal. `style` and
/// `extra` may accompany any content. Components collapse to a network
/// string only when they are an unstyled literal without siblings.
struct text_component {
    std::string text{};
    std::optional<translatable_content> translatable{};
    std::optional<std::string> keybind{};
    std::optional<score_content> score{};
    std::optional<selector_content> selector{};
    std::optional<nbt_content> nbt{};
    text_style style{};
    std::vector<text_component> extra{};

    friend auto operator==(const text_component &, const text_component &)
        -> bool = default;

    /// Build a plain literal component.
    [[nodiscard]] static auto literal(std::string text) -> text_component;
    /// Build a translatable component with an optional fallback and arguments.
    [[nodiscard]] static auto
    translatable_text(std::string key, std::optional<std::string> fallback,
                      std::vector<text_argument> with = {}) -> text_component;
};

inline text_component_ref::text_component_ref(const text_component &component)
    : value_{std::make_shared<const text_component>(component)} {}

inline text_component_ref::text_component_ref(text_component &&component)
    : value_{std::make_shared<const text_component>(std::move(component))} {}

inline auto operator==(const text_component_ref &lhs,
                       const text_component_ref &rhs) -> bool {
    if (!lhs.has_value() || !rhs.has_value()) {
        return lhs.has_value() == rhs.has_value();
    }
    return *lhs == *rhs;
}

inline text_argument::text_argument(const text_component &component)
    : value{text_component_ref{component}} {}

inline text_argument::text_argument(text_component &&component)
    : value{text_component_ref{std::move(component)}} {}

/// A network-NBT tag in encoded form. An empty payload is the end tag, which
/// the optional compound codec uses for absence.
struct nbt_blob {
    std::vector<std::byte> bytes{};

    friend auto operator==(const nbt_blob &, const nbt_blob &)
        -> bool = default;
};

/// Writes the stored tag bytes; an empty tag is written as the end tag.
[[nodiscard]] auto encode_nbt(writer &out, const nbt_blob &value) -> status;

/// Reads one complete network-NBT tag, copying its exact bytes. Nesting depth,
/// element counts and total size are bounded.
[[nodiscard]] auto decode_nbt(reader &in, nbt_blob &value) -> status;

/// A quantized vector. The wire form stores a shared exponent and three
/// 15-bit normalized components, or a single zero byte for the zero vector.
/// Decoding reproduces the quantized value, so it is not bit-identical to the
/// value that was encoded.
struct lp_vec3 {
    double x{0.0};
    double y{0.0};
    double z{0.0};

    friend auto operator==(const lp_vec3 &, const lp_vec3 &) -> bool = default;
};

/// Writes the quantized vector encoding, clamping components to the protocol
/// range.
[[nodiscard]] auto encode_lp_vec3(writer &out, const lp_vec3 &value) -> status;

/// Reads a quantized vector; truncated input is a parse error.
[[nodiscard]] auto decode_lp_vec3(reader &in, lp_vec3 &value) -> status;

/// A chat signature reference: either a cache id or the full 256-byte
/// signature.
struct message_signature_packed {
    std::uint32_t id{0};
    std::array<std::byte, 256> signature{};
    bool full{false};

    friend auto operator==(const message_signature_packed &,
                           const message_signature_packed &) -> bool = default;
};

/// Writes the id form (`id + 1`) or the full signature form (`0` + bytes).
[[nodiscard]] auto encode_message_signature_packed(
    writer &out, const message_signature_packed &value) -> status;

/// Reads either form; a full signature consumes exactly 256 bytes.
[[nodiscard]] auto
decode_message_signature_packed(reader &in, message_signature_packed &value)
    -> status;

/// A chat filter mask: a VarInt type (0 pass-through, 1 fully filtered,
/// 2 partially filtered) followed by a byte-set for the partial form.
struct filter_mask {
    std::uint32_t type{0};
    std::vector<std::byte> mask{};

    friend auto operator==(const filter_mask &, const filter_mask &)
        -> bool = default;
};

[[nodiscard]] auto encode_filter_mask(writer &out, const filter_mask &value)
    -> status;
[[nodiscard]] auto decode_filter_mask(reader &in, filter_mask &value) -> status;

/// A statistic identity: the stat type id and its value id, both VarInts.
struct stat_entry {
    std::uint32_t type{0};
    std::uint32_t value{0};

    friend auto operator==(const stat_entry &, const stat_entry &)
        -> bool = default;
    friend auto operator<=>(const stat_entry &, const stat_entry &)
        -> std::strong_ordering = default;
};

[[nodiscard]] auto encode_stat_entry(writer &out, const stat_entry &value)
    -> status;
[[nodiscard]] auto decode_stat_entry(reader &in, stat_entry &value) -> status;

/// One step of a stepped position path.
struct position_step {
    double x{0.0};
    double y{0.0};
    double z{0.0};
    std::uint32_t tick_offset{0};

    friend auto operator==(const position_step &, const position_step &)
        -> bool = default;
};

/// An entity position path: a linear end position (type 0) or a stepped list
/// (type 1).
struct position_path {
    std::uint32_t type{0};
    std::array<double, 3> end{};
    std::vector<position_step> steps{};

    friend auto operator==(const position_path &, const position_path &)
        -> bool = default;
};

[[nodiscard]] auto encode_position_path(writer &out, const position_path &value)
    -> status;
[[nodiscard]] auto decode_position_path(reader &in, position_path &value)
    -> status;

/// A map colour patch. A zero width means no patch; the remaining fields are
/// present only for a non-empty patch.
struct map_patch {
    std::uint8_t width{0};
    std::uint8_t height{0};
    std::uint8_t start_x{0};
    std::uint8_t start_y{0};
    std::vector<std::byte> colors{};

    friend auto operator==(const map_patch &, const map_patch &)
        -> bool = default;
};

[[nodiscard]] auto encode_map_patch(writer &out, const map_patch &value)
    -> status;
[[nodiscard]] auto decode_map_patch(reader &in, map_patch &value) -> status;

/// Advancement screen selection: action 0 opens a tab and carries its
/// identifier; action 1 closes the screen.
struct advancement_seen {
    std::uint32_t action{1};
    data::resource_location tab{};

    friend auto operator==(const advancement_seen &, const advancement_seen &)
        -> bool = default;
};

[[nodiscard]] auto encode_advancement_seen(writer &out,
                                           const advancement_seen &value)
    -> status;
[[nodiscard]] auto decode_advancement_seen(reader &in, advancement_seen &value)
    -> status;

/// One step of a stepped entity movement delta.
struct move_step {
    std::uint32_t ticks{0};
    std::int16_t x{0};
    std::int16_t y{0};
    std::int16_t z{0};

    friend auto operator==(const move_step &, const move_step &)
        -> bool = default;
};

/// An entity movement delta: a packed `on_ground`/step-count header followed
/// by either three shorts (step count zero) or that many stepped deltas.
struct vec_delta {
    bool on_ground{false};
    std::int16_t x{0};
    std::int16_t y{0};
    std::int16_t z{0};
    std::vector<move_step> steps{};

    friend auto operator==(const vec_delta &, const vec_delta &)
        -> bool = default;
};

[[nodiscard]] auto encode_vec_delta(writer &out, const vec_delta &value)
    -> status;
[[nodiscard]] auto decode_vec_delta(reader &in, vec_delta &value) -> status;

/// Stop-sound selector: flags bit 0 carries a source id and bit 1 a name.
struct sound_selector {
    std::uint32_t flags{0};
    std::uint32_t source{0};
    data::resource_location name{};

    friend auto operator==(const sound_selector &, const sound_selector &)
        -> bool = default;
};

[[nodiscard]] auto encode_sound_selector(writer &out,
                                         const sound_selector &value) -> status;
[[nodiscard]] auto decode_sound_selector(reader &in, sound_selector &value)
    -> status;

/// Scoreboard objective add/change/remove. The optional number format is not
/// modelled: the encoder writes its absent form and the decoder rejects a
/// present one.
struct objective_update {
    std::string name{};
    std::uint8_t method{0};
    text_component display{};
    std::uint32_t render_type{0};

    friend auto operator==(const objective_update &, const objective_update &)
        -> bool = default;
};

[[nodiscard]] auto encode_objective_update(writer &out,
                                           const objective_update &value)
    -> status;
[[nodiscard]] auto decode_objective_update(reader &in, objective_update &value)
    -> status;

/// Scoreboard team parameters, present for add/change.
struct team_parameters {
    text_component display{};
    text_component prefix{};
    text_component suffix{};
    std::uint32_t visibility{0};
    std::uint32_t collision{0};
    std::optional<std::uint32_t> color{};
    std::uint8_t options{0};

    friend auto operator==(const team_parameters &, const team_parameters &)
        -> bool = default;
};

/// Scoreboard team add/remove/change/join/leave payload.
struct team_update {
    std::string name{};
    std::uint8_t method{0};
    std::optional<team_parameters> parameters{};
    std::vector<std::string> players{};

    friend auto operator==(const team_update &, const team_update &)
        -> bool = default;
};

[[nodiscard]] auto encode_team_update(writer &out, const team_update &value)
    -> status;
[[nodiscard]] auto decode_team_update(reader &in, team_update &value) -> status;

/// One entry of a game profile's property list.
struct profile_property {
    std::string name{};
    std::string value{};
    std::optional<std::string> signature{};

    friend auto operator==(const profile_property &, const profile_property &)
        -> bool = default;
};

/// A remote chat session attached to a player-list entry.
struct chat_session_data {
    bool present{false};
    uuid session_id{};
    std::int64_t expires_at{0};
    std::vector<std::byte> key{};
    std::vector<std::byte> key_signature{};

    friend auto operator==(const chat_session_data &, const chat_session_data &)
        -> bool = default;
};

/// One player-list entry; fields are present according to the action bits.
struct player_info_entry {
    uuid id{};
    std::string name{};
    std::vector<profile_property> properties{};
    chat_session_data chat{};
    std::optional<std::uint32_t> game_mode{};
    std::optional<bool> listed{};
    std::optional<std::uint32_t> latency{};
    bool has_display_name{false};
    text_component display_name{};
    std::optional<std::uint32_t> list_order{};
    std::optional<bool> show_hat{};

    friend auto operator==(const player_info_entry &, const player_info_entry &)
        -> bool = default;
};

/// A player-info update: an action bit set followed by the entries.
struct player_info_update {
    std::uint8_t actions{0};
    std::vector<player_info_entry> entries{};

    friend auto operator==(const player_info_update &,
                           const player_info_update &) -> bool = default;
};

[[nodiscard]] auto encode_player_info_update(writer &out,
                                             const player_info_update &value)
    -> status;
[[nodiscard]] auto decode_player_info_update(reader &in,
                                             player_info_update &value)
    -> status;

/// A tracked waypoint with its operation. Type 0 is empty, 1 a block position,
/// 2 a chunk, 3 an azimuth.
struct tracked_waypoint {
    std::uint32_t operation{0};
    bool has_uuid{true};
    uuid id{};
    std::string name{};
    data::resource_location style{};
    std::optional<std::uint32_t> color{};
    std::uint32_t type{0};
    std::int32_t x{0};
    std::int32_t y{0};
    std::int32_t z{0};
    float angle{0.0F};

    friend auto operator==(const tracked_waypoint &, const tracked_waypoint &)
        -> bool = default;
};

[[nodiscard]] auto encode_tracked_waypoint(writer &out,
                                           const tracked_waypoint &value)
    -> status;
[[nodiscard]] auto decode_tracked_waypoint(reader &in, tracked_waypoint &value)
    -> status;

/// Durability already lost by a stack.
struct item_component_damage {
    std::uint32_t amount{0};

    friend auto operator==(const item_component_damage &,
                           const item_component_damage &) -> bool = default;
};

/// Replacement display name of a stack.
struct item_component_custom_name {
    text_component name{};

    friend auto operator==(const item_component_custom_name &,
                           const item_component_custom_name &)
        -> bool = default;
};

/// One enchantment and its level.
struct item_enchantment {
    std::uint32_t enchantment_id{0};
    std::uint32_t level{1};

    friend auto operator==(const item_enchantment &, const item_enchantment &)
        -> bool = default;
};

/// Enchantments carried by the stack itself, sorted by id.
struct item_component_enchantments {
    std::vector<item_enchantment> entries{};

    friend auto operator==(const item_component_enchantments &,
                           const item_component_enchantments &)
        -> bool = default;
};

using item_component =
    std::variant<item_component_damage, item_component_custom_name,
                 item_component_enchantments>;

/// Wire ids of the data component types the item-stack codec understands.
///
/// The patch on the wire is keyed by registry ids, so the decoder needs the
/// mapping the running server loaded. The server installs it once before it
/// accepts connections; a codec with no mapping decodes only empty patches and
/// reports any other patch as unsupported.
struct item_component_ids {
    std::uint32_t damage{0};
    std::uint32_t custom_name{0};
    std::uint32_t enchantments{0};
};

/// Install the component ids used by later decodes. Safe to call from any
/// thread; readers keep the snapshot they started with.
void set_item_component_ids(item_component_ids ids);

/// Current decode mapping, or an empty pointer before one is installed.
[[nodiscard]] auto item_component_ids_current() noexcept
    -> std::shared_ptr<const item_component_ids>;

/// An item stack on the wire.
///
/// `components` holds the added data components keyed by their wire type id and
/// is iterated in ascending id order, so the encoding is deterministic. The key
/// must be the wire id of the type the stored alternative encodes: a
/// `item_component_damage` under any other key writes a value the peer decodes
/// with the wrong codec.
/// `removed_components` holds the ids the patch removes from the item's
/// defaults. A stack with neither encodes the same two zero patch counts as a
/// stack without components.
struct item_stack {
    std::uint32_t count{0};
    std::uint32_t item_id{0};
    std::map<std::uint32_t, item_component> components{};
    std::set<std::uint32_t> removed_components{};

    friend auto operator==(const item_stack &, const item_stack &)
        -> bool = default;
};

/// Writes the count, the item id and the data-component patch.
[[nodiscard]] auto encode_item_stack(writer &out, const item_stack &value)
    -> status;

/// Reads a stack. A component type the codec does not model is reported as
/// unsupported, because its payload cannot be skipped without its codec.
[[nodiscard]] auto decode_item_stack(reader &in, item_stack &value) -> status;

/// An exact data-component predicate. The encoder writes the empty predicate
/// and the decoder rejects a non-empty list.
struct component_predicate {
    friend auto operator==(const component_predicate &,
                           const component_predicate &) -> bool = default;
};

[[nodiscard]] auto encode_component_predicate(writer &out,
                                              const component_predicate &value)
    -> status;
[[nodiscard]] auto decode_component_predicate(reader &in,
                                              component_predicate &value)
    -> status;

/// One side of a merchant trade: an item id, count and empty predicate.
struct item_cost {
    std::uint32_t item_id{0};
    std::uint32_t count{0};

    friend auto operator==(const item_cost &, const item_cost &)
        -> bool = default;
};

/// A merchant trade offer.
struct merchant_offer {
    item_cost cost_a{};
    item_stack result{};
    std::optional<item_cost> cost_b{};
    bool out_of_stock{false};
    std::int32_t uses{0};
    std::int32_t max_uses{0};
    std::int32_t xp{0};
    std::int32_t special_price_diff{0};
    float price_multiplier{0.0F};
    std::int32_t demand{0};

    friend auto operator==(const merchant_offer &, const merchant_offer &)
        -> bool = default;
};

[[nodiscard]] auto encode_merchant_offer(writer &out,
                                         const merchant_offer &value) -> status;
[[nodiscard]] auto decode_merchant_offer(reader &in, merchant_offer &value)
    -> status;

/// An item with a count and an empty component patch, used by advancement
/// icons. A non-empty patch is rejected by the decoder.
struct item_stack_template {
    std::uint32_t item_id{0};
    std::uint32_t count{1};

    friend auto operator==(const item_stack_template &,
                           const item_stack_template &) -> bool = default;
};

[[nodiscard]] auto encode_item_stack_template(writer &out,
                                              const item_stack_template &value)
    -> status;
[[nodiscard]] auto decode_item_stack_template(reader &in,
                                              item_stack_template &value)
    -> status;

/// An advancement display: title, description, icon, frame, flags and an
/// optional background.
struct advancement_display {
    text_component title{};
    text_component description{};
    item_stack_template icon{};
    std::uint32_t frame{0};
    std::int32_t flags{0};
    std::optional<data::resource_location> background{};

    friend auto operator==(const advancement_display &,
                           const advancement_display &) -> bool = default;
};

[[nodiscard]] auto encode_advancement_display(writer &out,
                                              const advancement_display &value)
    -> status;
[[nodiscard]] auto decode_advancement_display(reader &in,
                                              advancement_display &value)
    -> status;

/// Requirement groups; the outer list holds alternative groups of criteria.
struct advancement_requirements {
    std::vector<std::vector<std::string>> groups{};

    friend auto operator==(const advancement_requirements &,
                           const advancement_requirements &) -> bool = default;
};

[[nodiscard]] auto encode_advancement_requirements(
    writer &out, const advancement_requirements &value) -> status;
[[nodiscard]] auto
decode_advancement_requirements(reader &in, advancement_requirements &value)
    -> status;

/// One advancement: parent, display, requirements and telemetry flag.
struct advancement {
    std::optional<data::resource_location> parent{};
    bool has_display{false};
    advancement_display display{};
    advancement_requirements requirements{};
    bool sends_telemetry{false};

    friend auto operator==(const advancement &, const advancement &)
        -> bool = default;
};

[[nodiscard]] auto encode_advancement(writer &out, const advancement &value)
    -> status;
[[nodiscard]] auto decode_advancement(reader &in, advancement &value) -> status;

/// One criterion's completion state.
struct criterion_progress {
    std::string criterion{};
    std::optional<std::int64_t> obtained{};

    friend auto operator==(const criterion_progress &,
                           const criterion_progress &) -> bool = default;
};

/// Progress for one advancement.
struct advancement_progress {
    std::vector<criterion_progress> criteria{};

    friend auto operator==(const advancement_progress &,
                           const advancement_progress &) -> bool = default;
};

[[nodiscard]] auto
encode_advancement_progress(writer &out, const advancement_progress &value)
    -> status;
[[nodiscard]] auto decode_advancement_progress(reader &in,
                                               advancement_progress &value)
    -> status;

/// A set of item holders: either a named tag or a direct id list.
struct item_holder_set {
    bool named{false};
    data::resource_location tag{};
    std::vector<std::uint32_t> ids{};

    friend auto operator==(const item_holder_set &, const item_holder_set &)
        -> bool = default;
};

[[nodiscard]] auto encode_holder_set(writer &out, const item_holder_set &value)
    -> status;
[[nodiscard]] auto decode_holder_set(reader &in, item_holder_set &value)
    -> status;

/// A recipe slot display; the type selects which fields are present.
struct slot_display {
    std::uint32_t type{0};
    std::uint32_t item_id{0};
    item_stack_template stack{};
    item_holder_set tag{};
    std::uint32_t component_type{0};
    std::uint32_t pattern_id{0};
    std::vector<slot_display> children{};

    friend auto operator==(const slot_display &, const slot_display &)
        -> bool = default;
};

[[nodiscard]] auto encode_slot_display(writer &out, const slot_display &value)
    -> status;
[[nodiscard]] auto decode_slot_display(reader &in, slot_display &value)
    -> status;

/// A recipe display: type 0 shapeless, 1 shaped, 2 furnace, 3 stonecutter,
/// 4 smithing.
struct recipe_display {
    std::uint32_t type{0};
    std::uint32_t width{0};
    std::uint32_t height{0};
    std::uint32_t duration{0};
    float experience{0.0F};
    std::vector<slot_display> slots{};
    slot_display result{};
    slot_display station{};

    friend auto operator==(const recipe_display &, const recipe_display &)
        -> bool = default;
};

[[nodiscard]] auto encode_recipe_display(writer &out,
                                         const recipe_display &value) -> status;
[[nodiscard]] auto decode_recipe_display(reader &in, recipe_display &value)
    -> status;

/// One recipe book entry.
struct recipe_display_entry {
    std::uint32_t id{0};
    recipe_display display{};
    std::optional<std::uint32_t> group{};
    std::uint32_t category{0};
    bool has_requirements{false};
    std::vector<item_holder_set> requirements{};

    friend auto operator==(const recipe_display_entry &,
                           const recipe_display_entry &) -> bool = default;
};

[[nodiscard]] auto
encode_recipe_display_entry(writer &out, const recipe_display_entry &value)
    -> status;
[[nodiscard]] auto decode_recipe_display_entry(reader &in,
                                               recipe_display_entry &value)
    -> status;

/// One selectable stonecutter recipe: an input set and its display.
struct selectable_recipe_entry {
    item_holder_set input{};
    slot_display display{};

    friend auto operator==(const selectable_recipe_entry &,
                           const selectable_recipe_entry &) -> bool = default;
};

/// The selectable recipe list sent with recipe updates.
struct single_input_set {
    std::vector<selectable_recipe_entry> entries{};

    friend auto operator==(const single_input_set &, const single_input_set &)
        -> bool = default;
};

[[nodiscard]] auto encode_single_input_set(writer &out,
                                           const single_input_set &value)
    -> status;
[[nodiscard]] auto decode_single_input_set(reader &in, single_input_set &value)
    -> status;

/// A particle definition. The type selects the payload fields.
struct particle_options {
    std::uint32_t type{0};
    std::uint32_t block_state{0};
    std::int32_t color{0};
    std::int32_t from_color{0};
    std::int32_t to_color{0};
    std::int32_t water_blocks{0};
    std::int32_t duration{0};
    std::int32_t delay{0};
    std::int32_t arrival_ticks{0};
    std::int32_t entity_id{0};
    float scale{0.0F};
    float power{0.0F};
    float roll{0.0F};
    float burst_impulse{0.0F};
    float y_offset{0.0F};
    bool entity_source{false};
    std::int64_t source_pos{0};
    double x{0.0};
    double y{0.0};
    double z{0.0};
    item_stack_template stack{};

    friend auto operator==(const particle_options &, const particle_options &)
        -> bool = default;
};

[[nodiscard]] auto encode_particle_options(writer &out,
                                           const particle_options &value)
    -> status;
[[nodiscard]] auto decode_particle_options(reader &in, particle_options &value)
    -> status;

/// One node in a debug path.
struct debug_path_node {
    std::int32_t x{0};
    std::int32_t y{0};
    std::int32_t z{0};
    float walked_distance{0.0F};
    float cost_malus{0.0F};
    float f{0.0F};
    bool closed{false};
    std::uint32_t type{0};

    friend auto operator==(const debug_path_node &, const debug_path_node &)
        -> bool = default;
};

/// One goal entry in a debug goal dump.
struct debug_goal {
    std::uint32_t priority{0};
    bool running{false};
    std::string name{};

    friend auto operator==(const debug_goal &, const debug_goal &)
        -> bool = default;
};

/// One structure piece in a debug structure dump.
struct debug_structure_piece {
    std::int64_t min_pos{0};
    std::int64_t max_pos{0};
    bool start{false};

    friend auto operator==(const debug_structure_piece &,
                           const debug_structure_piece &) -> bool = default;
};

/// Debug subscription value; the subscription id selects the fields.
struct debug_value {
    std::vector<debug_path_node> nodes_a{};
    std::vector<debug_path_node> nodes_b{};
    std::vector<debug_path_node> nodes_c{};
    std::vector<debug_path_node> nodes_d{};
    std::vector<debug_goal> goals{};
    std::vector<debug_structure_piece> pieces{};
    std::vector<std::int64_t> positions_a{};
    std::vector<std::int64_t> positions_b{};
    std::vector<std::string> strings_a{};
    std::vector<std::string> strings_b{};
    std::vector<std::string> strings_c{};
    std::vector<std::string> strings_d{};
    std::int64_t pos_a{0};
    std::int64_t pos_b{0};
    std::int64_t pos_c{0};
    std::uint32_t u_a{0};
    std::uint32_t u_b{0};
    std::uint32_t u_c{0};
    std::int32_t i_a{0};
    std::int32_t i_b{0};
    float f_a{0.0F};
    float f_b{0.0F};
    float f_c{0.0F};
    double d_a{0.0};
    double d_b{0.0};
    double d_c{0.0};
    bool has_a{false};
    bool has_b{false};
    bool flag_a{false};
    bool flag_b{false};
    std::string s_a{};
    std::string s_b{};
    std::string s_c{};

    friend auto operator==(const debug_value &, const debug_value &)
        -> bool = default;
};

/// A debug subscription update: id, optional value.
struct debug_subscription_update {
    std::uint32_t subscription{0};
    bool has_value{false};
    debug_value value{};

    friend auto operator==(const debug_subscription_update &,
                           const debug_subscription_update &) -> bool = default;
};

/// A debug subscription event: id and value.
struct debug_subscription_event {
    std::uint32_t subscription{0};
    debug_value value{};

    friend auto operator==(const debug_subscription_event &,
                           const debug_subscription_event &) -> bool = default;
};

[[nodiscard]] auto encode_debug_subscription_update(
    writer &out, const debug_subscription_update &value) -> status;
[[nodiscard]] auto
decode_debug_subscription_update(reader &in, debug_subscription_update &value)
    -> status;
[[nodiscard]] auto encode_debug_subscription_event(
    writer &out, const debug_subscription_event &value) -> status;
[[nodiscard]] auto
decode_debug_subscription_event(reader &in, debug_subscription_event &value)
    -> status;

/// One node of the clientbound command tree.
struct command_node {
    std::uint8_t flags{0};
    std::vector<std::uint32_t> children{};
    std::uint32_t redirect{0};
    std::string name{};
    std::uint32_t parser_id{0};
    std::uint8_t number_flags{0};
    double number_min{0.0};
    double number_max{0.0};
    std::int64_t integer_min{0};
    std::int64_t integer_max{0};
    std::uint32_t string_type{0};
    std::uint8_t entity_flags{0};
    std::int32_t time_min{0};
    data::resource_location registry_key{};
    bool has_suggestions{false};
    data::resource_location suggestions{};

    friend auto operator==(const command_node &, const command_node &)
        -> bool = default;
};

/// The clientbound command tree.
struct command_tree {
    std::vector<command_node> nodes{};
    std::uint32_t root_index{0};

    friend auto operator==(const command_tree &, const command_tree &)
        -> bool = default;
};

[[nodiscard]] auto encode_command_tree(writer &out, const command_tree &value)
    -> status;
[[nodiscard]] auto decode_command_tree(reader &in, command_tree &value)
    -> status;

/// The scalar fields of a container click; changed-slot and carried-item
/// HashedStack payloads are parsed but not retained.
struct container_click_data {
    std::int32_t container_id{0};
    std::int32_t state_id{0};
    std::int16_t slot_num{0};
    std::int8_t button_num{0};
    std::uint32_t container_input{0};

    friend auto operator==(const container_click_data &,
                           const container_click_data &) -> bool = default;
};

[[nodiscard]] auto
encode_container_click_data(writer &out, const container_click_data &value)
    -> status;
[[nodiscard]] auto decode_container_click_data(reader &in,
                                               container_click_data &value)
    -> status;

/// One entity metadata entry. The active representation is selected by the
/// serializer id; unused fields keep their defaults.
struct metadata_value {
    std::uint8_t index{0};
    std::uint32_t serializer{0};
    std::int64_t integer{0};
    double floating{0.0};
    std::string text{};
    text_component component{};
    item_stack stack{};
    bool flag{false};
    std::array<double, 4> vector{};
    std::array<std::uint32_t, 3> ids{};
    data::resource_location dimension{};
    std::int64_t position{0};

    friend auto operator==(const metadata_value &, const metadata_value &)
        -> bool = default;
};

/// An entity metadata list ending with the 255 terminator.
struct entity_metadata {
    std::vector<metadata_value> values{};

    friend auto operator==(const entity_metadata &, const entity_metadata &)
        -> bool = default;
};

[[nodiscard]] auto encode_entity_metadata(writer &out,
                                          const entity_metadata &value)
    -> status;
[[nodiscard]] auto decode_entity_metadata(reader &in, entity_metadata &value)
    -> status;

/// Maximum component nesting depth; the root component is depth 1.
inline constexpr std::uint32_t max_text_component_depth = 64U;

/// Maximum element count of one `with` or `extra` list.
inline constexpr std::size_t max_text_component_list_size = 1024U;

/// Maximum number of components in one encoded or decoded tree.
inline constexpr std::size_t max_text_component_nodes = 4096U;

/// Maximum encoded byte length of one network-NBT text component tag.
inline constexpr std::size_t max_text_component_bytes = 1U << 20U;

/// Maximum NBT tag count (including scalar argument tags) in one encoded or
/// decoded text component document.
inline constexpr std::size_t max_text_component_nbt_tags = 131'072U;

inline auto text_component::literal(std::string text) -> text_component {
    return text_component{.text = std::move(text)};
}

inline auto text_component::translatable_text(
    std::string key, std::optional<std::string> fallback,
    std::vector<text_argument> with) -> text_component {
    return text_component{
        .translatable =
            translatable_content{
                .key = std::move(key),
                .fallback = std::move(fallback),
                .with = std::move(with),
            },
    };
}

/// Writes one network-NBT text component tag: a string for an unstyled
/// literal without siblings, otherwise a compound carrying the content,
/// style fields and `extra` list. Every string field must be valid BMP UTF-8
/// without NUL and fit the NBT u16 length (the existing string rules).
/// Encoding is canonical and deterministic (sorted compound fields, absent
/// default fields omitted) and rejects invalid field combinations, nesting
/// beyond `max_text_component_depth`, more than `max_text_component_nodes`
/// components, lists larger than `max_text_component_list_size`, more than
/// `max_text_component_nbt_tags` NBT tags, or output larger than
/// `max_text_component_bytes`. The network-NBT representation is additionally
/// bounded by a nesting depth of `2 * max_text_component_depth + 2`, a
/// 65535-byte string limit, and collection lengths of at most
/// `max_text_component_list_size` elements. On failure the writer is not
/// modified.
[[nodiscard]] auto encode_text_component(writer &out,
                                         const text_component &value) -> status;

/// Reads one network-NBT text component tag into `value`, supporting the
/// string, legacy component-list and compound forms with the 26.3 field names
/// (including the compact and `type`/`source` discriminated forms and mixed
/// list wrapping) and the typed forms' consistency checks. Malformed,
/// truncated, wrong-type, unknown-field, ambiguous, conflicting or over-limit
/// input is rejected with `parse_error`, using the same component, NBT tag
/// count, byte (at least `max_text_component_bytes`), depth, string and list
/// bounds as encoding. A root tag that is valid NBT but not a string, list or
/// compound is rejected with `unsupported`; valid protocol forms this codec
/// does not model (object contents, inline dialogs, item component patches
/// and custom click payloads) are also rejected with `unsupported`. On
/// failure `value` and the reader position are left unchanged.
[[nodiscard]] auto decode_text_component(reader &in, text_component &value)
    -> status;

} // namespace refrain::net
