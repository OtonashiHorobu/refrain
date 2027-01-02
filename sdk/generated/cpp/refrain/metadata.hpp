// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// GENERATED FILE - DO NOT EDIT.
// Source of truth: RSC/RIDL schemas (schema/, sdk/idl/).
// Regenerate with: refrain-tools schema gen
// Schema format: v1
// Schema hash: 05e2c291dc8de7e7

#ifndef REFRAIN_GENERATED_CPP_REFRAIN_METADATA_HPP
#define REFRAIN_GENERATED_CPP_REFRAIN_METADATA_HPP

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#define REFRAIN_METADATA_HAS_SCHEMA_SOURCES 1

// Generated runtime schema metadata. This is data for the
// sealed `refrain:host.metadata` service, not C++ `reflect<T>`.
namespace refrain::metadata {

struct enum_value_entry {
    std::string_view name;
    std::int64_t value;
};

struct integer_bounds { std::int64_t minimum, maximum; };
struct field_entry {
    std::string_view name;
    std::string_view type_id;
    std::uint32_t offset;
    std::uint32_t size;
    std::uint32_t flags;
    std::optional<std::string_view> default_value{};
    std::optional<integer_bounds> bounds{};
};

struct type_entry {
    std::string_view id;
    std::uint32_t kind;
    std::uint32_t size;
    std::uint32_t alignment;
    std::span<const field_entry> fields;
    std::span<const enum_value_entry> values;
};

struct contract_entry {
    std::string_view id;
    std::uint32_t abi_major;
    std::uint32_t abi_minor;
    std::uint32_t abi_patch;
    std::string_view schema_hash;
    std::uint32_t method_count;
    std::string_view scope;
    bool isolatable;
};

/// One generated type declared by a schema source file. The path is
/// the repository-relative schema resource path, so a manifest can
/// name a schema file and the resolver can find its declarations.
struct schema_source_entry {
    std::string_view path;
    std::string_view type_id;
};

struct event_entry {
    std::string_view id;
    std::string_view module;
    std::uint64_t type;
    std::uint32_t dispatch;
    std::string_view dispatch_name;
    bool batch;
    bool cancellable;
    std::uint32_t payload_size;
    std::string_view module_version;
};

namespace detail {
inline constexpr std::array<enum_value_entry, 8> refrain_core_core_error_values{
    enum_value_entry{"invalid_argument" , 1},
    enum_value_entry{"not_found" , 2},
    enum_value_entry{"already_exists" , 3},
    enum_value_entry{"permission_denied" , 4},
    enum_value_entry{"io_error" , 5},
    enum_value_entry{"out_of_memory" , 6},
    enum_value_entry{"unsupported" , 7},
    enum_value_entry{"version_mismatch" , 8},
};
inline constexpr std::array<enum_value_entry, 11> refrain_core_chunk_status_values{
    enum_value_entry{"empty" , 0},
    enum_value_entry{"structure_starts" , 1},
    enum_value_entry{"structure_references" , 2},
    enum_value_entry{"biomes" , 3},
    enum_value_entry{"noise" , 4},
    enum_value_entry{"surface" , 5},
    enum_value_entry{"carvers" , 6},
    enum_value_entry{"features" , 7},
    enum_value_entry{"light" , 8},
    enum_value_entry{"spawn" , 9},
    enum_value_entry{"full" , 10},
};
inline constexpr std::array<enum_value_entry, 6> refrain_core_block_face_values{
    enum_value_entry{"north" , 0},
    enum_value_entry{"east" , 1},
    enum_value_entry{"south" , 2},
    enum_value_entry{"west" , 3},
    enum_value_entry{"up" , 4},
    enum_value_entry{"down" , 5},
};
inline constexpr std::array<field_entry, 2> refrain_core_chunk_pos_fields{
    field_entry{"x" , "i32", 4, 4, 0},
    field_entry{"z" , "i32", 8, 4, 0},
};
inline constexpr std::array<field_entry, 3> refrain_core_block_pos_fields{
    field_entry{"x" , "i32", 4, 4, 0},
    field_entry{"y" , "i32", 8, 4, 0},
    field_entry{"z" , "i32", 12, 4, 0},
};
inline constexpr std::array<field_entry, 5> refrain_core_chunk_section_view_fields{
    field_entry{"section_y" , "i32", 4, 4, 0},
    field_entry{"block_count" , "u16", 8, 2, 0},
    field_entry{"bits_per_entry" , "u8", 10, 1, 0},
    field_entry{"flags" , "u8", 11, 1, 0},
    field_entry{"block_entities" , "slice<refrain::core::block_pos>", 16, 16, 0},
};
inline constexpr std::array<field_entry, 4> refrain_core_chunk_view_fields{
    field_entry{"pos" , "refrain::core::chunk_pos", 4, 12, 0},
    field_entry{"status" , "refrain::core::chunk_status", 16, 4, 0},
    field_entry{"section_count" , "u32", 20, 4, 0},
    field_entry{"sections" , "slice<refrain::core::chunk_section_view>", 24, 16, 0},
};
inline constexpr std::array<field_entry, 3> refrain_core_block_change_fields{
    field_entry{"pos" , "refrain::core::block_pos", 4, 16, 0},
    field_entry{"old_state" , "u32", 20, 4, 0},
    field_entry{"new_state" , "u32", 24, 4, 0},
};
inline constexpr std::array<field_entry, 4> refrain_core_chunk_buffer_fields{
    field_entry{"pos" , "refrain::core::chunk_pos", 4, 12, 0},
    field_entry{"generation" , "u32", 16, 4, 0},
    field_entry{"word_count" , "u32", 20, 4, 0},
    field_entry{"data" , "bytes", 24, 16, 0},
};
inline constexpr std::array<enum_value_entry, 13> refrain_host_core_host_error_values{
    enum_value_entry{"invalid_argument" , 1},
    enum_value_entry{"not_found" , 2},
    enum_value_entry{"permission_denied" , 3},
    enum_value_entry{"version_mismatch" , 4},
    enum_value_entry{"unsupported" , 5},
    enum_value_entry{"not_initialized" , 6},
    enum_value_entry{"out_of_memory" , 7},
    enum_value_entry{"limit_exceeded" , 8},
    enum_value_entry{"thread_violation" , 9},
    enum_value_entry{"internal" , 10},
    enum_value_entry{"already_exists" , 11},
    enum_value_entry{"io_error" , 12},
    enum_value_entry{"stale" , 13},
};
inline constexpr std::array<field_entry, 3> refrain_host_core_host_version_fields{
    field_entry{"major" , "u32", 4, 4, 0},
    field_entry{"minor" , "u32", 8, 4, 0},
    field_entry{"patch" , "u32", 12, 4, 0},
};
inline constexpr std::array<field_entry, 4> refrain_host_core_provider_ref_fields{
    field_entry{"vtable" , "opaque_ptr", 8, 8, 0},
    field_entry{"self" , "opaque_ptr", 16, 8, 0},
    field_entry{"abi_major" , "u32", 24, 4, 0},
    field_entry{"reserved" , "u32", 28, 4, 0},
};
inline constexpr std::array<field_entry, 3> refrain_host_core_provider_handle_fields{
    field_entry{"provider" , "refrain::host::core::provider_ref", 8, 32, 0},
    field_entry{"generation" , "u64", 40, 8, 0},
    field_entry{"epoch" , "u64", 48, 8, 0},
};
inline constexpr std::array<enum_value_entry, 9> refrain_host_kernel_kernel_error_values{
    enum_value_entry{"invalid_argument" , 1},
    enum_value_entry{"not_found" , 2},
    enum_value_entry{"permission_denied" , 3},
    enum_value_entry{"unsupported" , 4},
    enum_value_entry{"out_of_memory" , 5},
    enum_value_entry{"cancelled" , 6},
    enum_value_entry{"timeout" , 7},
    enum_value_entry{"thread_violation" , 8},
    enum_value_entry{"internal" , 9},
};
inline constexpr std::array<enum_value_entry, 3> refrain_host_metadata_metadata_error_values{
    enum_value_entry{"invalid_argument" , 1},
    enum_value_entry{"not_found" , 2},
    enum_value_entry{"internal" , 3},
};
inline constexpr std::array<enum_value_entry, 5> refrain_host_metadata_type_kind_values{
    enum_value_entry{"structure" , 0},
    enum_value_entry{"enumeration" , 1},
    enum_value_entry{"flags" , 2},
    enum_value_entry{"record" , 3},
    enum_value_entry{"packet" , 4},
};
inline constexpr std::array<field_entry, 6> refrain_host_metadata_type_info_fields{
    field_entry{"id" , "string", 8, 16, 0},
    field_entry{"kind" , "refrain::host::metadata::type_kind", 24, 4, 0},
    field_entry{"size" , "u32", 28, 4, 0},
    field_entry{"alignment" , "u32", 32, 4, 0},
    field_entry{"field_count" , "u32", 36, 4, 0},
    field_entry{"enum_count" , "u32", 40, 4, 0},
};
inline constexpr std::array<field_entry, 5> refrain_host_metadata_field_info_fields{
    field_entry{"name" , "string", 8, 16, 0},
    field_entry{"type_id" , "string", 24, 16, 0},
    field_entry{"offset" , "u32", 40, 4, 0},
    field_entry{"size" , "u32", 44, 4, 0},
    field_entry{"flags" , "u32", 48, 4, 0},
};
inline constexpr std::array<field_entry, 2> refrain_host_metadata_enum_value_info_fields{
    field_entry{"name" , "string", 8, 16, 0},
    field_entry{"value" , "i64", 24, 8, 0},
};
inline constexpr std::array<field_entry, 6> refrain_host_metadata_contract_info_fields{
    field_entry{"id" , "string", 8, 16, 0},
    field_entry{"abi_major" , "u32", 24, 4, 0},
    field_entry{"abi_minor" , "u32", 28, 4, 0},
    field_entry{"abi_patch" , "u32", 32, 4, 0},
    field_entry{"schema_hash" , "string", 40, 16, 0},
    field_entry{"method_count" , "u32", 56, 4, 0},
};
inline constexpr std::array<enum_value_entry, 10> refrain_host_platform_platform_error_values{
    enum_value_entry{"invalid_argument" , 1},
    enum_value_entry{"not_found" , 2},
    enum_value_entry{"permission_denied" , 3},
    enum_value_entry{"io_error" , 4},
    enum_value_entry{"out_of_memory" , 5},
    enum_value_entry{"unsupported" , 6},
    enum_value_entry{"already_exists" , 7},
    enum_value_entry{"read_only" , 8},
    enum_value_entry{"limit_exceeded" , 9},
    enum_value_entry{"internal" , 10},
};
inline constexpr std::array<enum_value_entry, 6> refrain_host_platform_file_open_flags_values{
    enum_value_entry{"read_only" , 1},
    enum_value_entry{"read_write" , 2},
    enum_value_entry{"create" , 4},
    enum_value_entry{"exclusive" , 8},
    enum_value_entry{"truncate" , 16},
    enum_value_entry{"no_follow" , 32},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_common_known_pack_fields{
    field_entry{"pack_namespace" , "string", 0, 0, 0},
    field_entry{"id" , "string", 0, 0, 0},
    field_entry{"version" , "string", 0, 0, 0},
};
inline constexpr std::array<enum_value_entry, 3> refrain_protocol_v777_common_chat_visibility_values{
    enum_value_entry{"full" , 0},
    enum_value_entry{"system" , 1},
    enum_value_entry{"hidden" , 2},
};
inline constexpr std::array<enum_value_entry, 2> refrain_protocol_v777_common_humanoid_arm_values{
    enum_value_entry{"left" , 0},
    enum_value_entry{"right" , 1},
};
inline constexpr std::array<enum_value_entry, 3> refrain_protocol_v777_common_particle_status_values{
    enum_value_entry{"all" , 0},
    enum_value_entry{"decreased" , 1},
    enum_value_entry{"minimal" , 2},
};
inline constexpr std::array<field_entry, 9> refrain_protocol_v777_common_client_information_data_fields{
    field_entry{"language" , "string", 0, 0, 0},
    field_entry{"view_distance" , "u8", 0, 0, 0},
    field_entry{"visibility" , "refrain::protocol::v777::common::chat_visibility", 0, 0, 0},
    field_entry{"chat_colors" , "bool", 0, 0, 0},
    field_entry{"model_customization" , "u8", 0, 0, 0},
    field_entry{"main_hand" , "refrain::protocol::v777::common::humanoid_arm", 0, 0, 0},
    field_entry{"text_filtering" , "bool", 0, 0, 0},
    field_entry{"allows_listing" , "bool", 0, 0, 0},
    field_entry{"particles" , "refrain::protocol::v777::common::particle_status", 0, 0, 0},
};
inline constexpr std::array<enum_value_entry, 8> refrain_protocol_v777_common_resource_pack_action_values{
    enum_value_entry{"successfully_loaded" , 0},
    enum_value_entry{"declined" , 1},
    enum_value_entry{"failed_download" , 2},
    enum_value_entry{"accepted" , 3},
    enum_value_entry{"downloaded" , 4},
    enum_value_entry{"invalid_url" , 5},
    enum_value_entry{"failed_reload" , 6},
    enum_value_entry{"discarded" , 7},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_configuration_clientbound_custom_payload_fields{
    field_entry{"channel" , "identifier", 0, 0, 0},
    field_entry{"data" , "bytes", 0, 0, 0},
};
inline constexpr std::array<field_entry, 0> refrain_protocol_v777_configuration_clientbound_finish_configuration_fields{
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_configuration_clientbound_keep_alive_fields{
    field_entry{"id" , "i64", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_configuration_clientbound_ping_fields{
    field_entry{"id" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_configuration_clientbound_update_enabled_features_fields{
    field_entry{"features" , "array<identifier>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_configuration_clientbound_select_known_packs_fields{
    field_entry{"packs" , "array<refrain::protocol::v777::common::known_pack>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_configuration_clientbound_cookie_request_fields{
    field_entry{"key" , "identifier", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_configuration_clientbound_disconnect_fields{
    field_entry{"payload" , "text_component", 0, 0, 0},
};
inline constexpr std::array<field_entry, 0> refrain_protocol_v777_configuration_clientbound_reset_chat_fields{
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_configuration_clientbound_registry_data_fields{
    field_entry{"registry" , "identifier", 0, 0, 0},
    field_entry{"entries" , "array<refrain::protocol::v777::wire::wire_packed_registry_entry>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_configuration_clientbound_resource_pack_pop_fields{
    field_entry{"id" , "optional<uuid>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 5> refrain_protocol_v777_configuration_clientbound_resource_pack_push_fields{
    field_entry{"id" , "uuid", 0, 0, 0},
    field_entry{"url" , "string", 0, 0, 0},
    field_entry{"hash" , "string", 0, 0, 0},
    field_entry{"required" , "bool", 0, 0, 0},
    field_entry{"prompt" , "optional<text_component>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_configuration_clientbound_post_effects_fields{
    field_entry{"post_effects" , "array<identifier>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_configuration_clientbound_store_cookie_fields{
    field_entry{"key" , "identifier", 0, 0, 0},
    field_entry{"payload" , "bytes", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_configuration_clientbound_transfer_fields{
    field_entry{"host" , "string", 0, 0, 0},
    field_entry{"port" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_configuration_clientbound_update_tags_fields{
    field_entry{"tags" , "map<identifier,refrain::protocol::v777::wire::wire_network_payload>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_configuration_clientbound_custom_report_details_fields{
    field_entry{"details" , "map<string,string>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_configuration_clientbound_server_links_fields{
    field_entry{"links" , "array<refrain::protocol::v777::wire::wire_untrusted_entry>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 0> refrain_protocol_v777_configuration_clientbound_clear_dialog_fields{
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_configuration_clientbound_show_dialog_fields{
    field_entry{"dialog" , "holder<nbt>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_configuration_clientbound_code_of_conduct_fields{
    field_entry{"code_of_conduct" , "string", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_configuration_serverbound_client_information_fields{
    field_entry{"information" , "refrain::protocol::v777::common::client_information_data", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_configuration_serverbound_cookie_response_fields{
    field_entry{"key" , "identifier", 0, 0, 0},
    field_entry{"payload" , "optional<bytes>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_configuration_serverbound_custom_payload_fields{
    field_entry{"channel" , "identifier", 0, 0, 0},
    field_entry{"data" , "bytes", 0, 0, 0},
};
inline constexpr std::array<field_entry, 0> refrain_protocol_v777_configuration_serverbound_finish_configuration_fields{
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_configuration_serverbound_keep_alive_fields{
    field_entry{"id" , "i64", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_configuration_serverbound_pong_fields{
    field_entry{"id" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_configuration_serverbound_resource_pack_fields{
    field_entry{"id" , "uuid", 0, 0, 0},
    field_entry{"action" , "refrain::protocol::v777::common::resource_pack_action", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_configuration_serverbound_select_known_packs_fields{
    field_entry{"packs" , "array<refrain::protocol::v777::common::known_pack>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 0> refrain_protocol_v777_configuration_serverbound_accept_code_of_conduct_fields{
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_configuration_serverbound_custom_click_action_fields{
    field_entry{"id" , "identifier", 0, 0, 0},
    field_entry{"payload" , "nbt", 0, 0, 0},
};
inline constexpr std::array<field_entry, 4> refrain_protocol_v777_handshake_serverbound_intention_fields{
    field_entry{"protocol" , "u32", 0, 0, 0},
    field_entry{"host" , "string", 0, 0, 0},
    field_entry{"port" , "u16", 0, 0, 0},
    field_entry{"next" , "u32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_login_clientbound_profile_property_fields{
    field_entry{"name" , "string", 0, 0, 0},
    field_entry{"value" , "string", 0, 0, 0},
    field_entry{"signature" , "optional<string>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_login_clientbound_login_disconnect_fields{
    field_entry{"reason" , "string", 0, 0, 0},
};
inline constexpr std::array<field_entry, 4> refrain_protocol_v777_login_clientbound_hello_fields{
    field_entry{"server_id" , "string", 0, 0, 0},
    field_entry{"public_key" , "bytes", 0, 0, 0},
    field_entry{"challenge" , "bytes", 0, 0, 0},
    field_entry{"should_authenticate" , "bool", 0, 0, 0},
};
inline constexpr std::array<field_entry, 6> refrain_protocol_v777_login_clientbound_login_finished_fields{
    field_entry{"profile_high" , "i64", 0, 0, 0},
    field_entry{"profile_low" , "i64", 0, 0, 0},
    field_entry{"name" , "string", 0, 0, 0},
    field_entry{"properties" , "array<refrain::protocol::v777::login::clientbound::profile_property>", 0, 0, 0},
    field_entry{"session_high" , "i64", 0, 0, 0},
    field_entry{"session_low" , "i64", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_login_clientbound_login_compression_fields{
    field_entry{"threshold" , "u32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_login_clientbound_custom_query_fields{
    field_entry{"transaction_id" , "varint_id", 0, 0, 0},
    field_entry{"channel" , "identifier", 0, 0, 0},
    field_entry{"data" , "bytes", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_login_clientbound_cookie_request_fields{
    field_entry{"key" , "identifier", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_login_serverbound_hello_fields{
    field_entry{"name" , "string", 0, 0, 0},
    field_entry{"profile_high" , "i64", 0, 0, 0},
    field_entry{"profile_low" , "i64", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_login_serverbound_key_fields{
    field_entry{"keybytes" , "bytes", 0, 0, 0},
    field_entry{"encrypted_challenge" , "bytes", 0, 0, 0},
};
inline constexpr std::array<field_entry, 0> refrain_protocol_v777_login_serverbound_login_acknowledged_fields{
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_login_serverbound_custom_query_answer_fields{
    field_entry{"transaction_id" , "varint_id", 0, 0, 0},
    field_entry{"has_payload" , "bool", 0, 0, 0},
    field_entry{"data" , "bytes", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_login_serverbound_cookie_response_fields{
    field_entry{"key" , "identifier", 0, 0, 0},
    field_entry{"payload" , "optional<bytes>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_global_pos_fields{
    field_entry{"dimension" , "identifier", 0, 0, 0},
    field_entry{"position" , "i64", 0, 0, 0},
};
inline constexpr std::array<field_entry, 10> refrain_protocol_v777_play_clientbound_spawn_info_fields{
    field_entry{"dimension_type" , "u32", 0, 0, 0},
    field_entry{"dimension" , "identifier", 0, 0, 0},
    field_entry{"seed" , "i64", 0, 0, 0},
    field_entry{"game_type" , "u32", 0, 0, 0},
    field_entry{"previous_game_type" , "optional<u32>", 0, 0, 0},
    field_entry{"debug" , "bool", 0, 0, 0},
    field_entry{"flat" , "bool", 0, 0, 0},
    field_entry{"last_death_location" , "optional<refrain::protocol::v777::play::clientbound::global_pos>", 0, 0, 0},
    field_entry{"portal_cooldown" , "u32", 0, 0, 0},
    field_entry{"sea_level" , "u32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 4> refrain_protocol_v777_play_clientbound_clock_update_fields{
    field_entry{"clock" , "u32", 0, 0, 0},
    field_entry{"total_ticks" , "i64", 0, 0, 0},
    field_entry{"partial_tick" , "f32", 0, 0, 0},
    field_entry{"rate" , "f32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_block_changed_ack_fields{
    field_entry{"sequence" , "u32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_block_update_fields{
    field_entry{"position" , "i64", 0, 0, 0},
    field_entry{"state" , "u32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_change_difficulty_fields{
    field_entry{"difficulty" , "u32", 0, 0, 0},
    field_entry{"locked" , "bool", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_chunk_batch_finished_fields{
    field_entry{"batch_size" , "u32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 0> refrain_protocol_v777_play_clientbound_chunk_batch_start_fields{
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_entity_event_fields{
    field_entry{"entity_id" , "i32", 0, 0, 0},
    field_entry{"event" , "u8", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_game_event_fields{
    field_entry{"event" , "u8", 0, 0, 0},
    field_entry{"value" , "f32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 8> refrain_protocol_v777_play_clientbound_initialize_border_fields{
    field_entry{"center_x" , "f64", 0, 0, 0},
    field_entry{"center_z" , "f64", 0, 0, 0},
    field_entry{"old_size" , "f64", 0, 0, 0},
    field_entry{"new_size" , "f64", 0, 0, 0},
    field_entry{"lerp_time" , "i64", 0, 0, 0},
    field_entry{"absolute_max_size" , "u32", 0, 0, 0},
    field_entry{"warning_blocks" , "u32", 0, 0, 0},
    field_entry{"warning_time" , "u32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_keep_alive_fields{
    field_entry{"id" , "i64", 0, 0, 0},
};
inline constexpr std::array<field_entry, 12> refrain_protocol_v777_play_clientbound_login_fields{
    field_entry{"player_id" , "i32", 0, 0, 0},
    field_entry{"hardcore" , "bool", 0, 0, 0},
    field_entry{"levels" , "array<identifier>", 0, 0, 0},
    field_entry{"max_players" , "u32", 0, 0, 0},
    field_entry{"chunk_radius" , "u32", 0, 0, 0},
    field_entry{"simulation_distance" , "u32", 0, 0, 0},
    field_entry{"reduced_debug_info" , "bool", 0, 0, 0},
    field_entry{"show_death_screen" , "bool", 0, 0, 0},
    field_entry{"limited_crafting" , "bool", 0, 0, 0},
    field_entry{"spawn" , "refrain::protocol::v777::play::clientbound::spawn_info", 0, 0, 0},
    field_entry{"online_mode" , "bool", 0, 0, 0},
    field_entry{"enforces_secure_chat" , "bool", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_play_clientbound_player_abilities_fields{
    field_entry{"flags" , "u8", 0, 0, 0},
    field_entry{"flying_speed" , "f32", 0, 0, 0},
    field_entry{"walking_speed" , "f32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 10> refrain_protocol_v777_play_clientbound_player_position_fields{
    field_entry{"id" , "u32", 0, 0, 0},
    field_entry{"x" , "f64", 0, 0, 0},
    field_entry{"y" , "f64", 0, 0, 0},
    field_entry{"z" , "f64", 0, 0, 0},
    field_entry{"delta_x" , "f64", 0, 0, 0},
    field_entry{"delta_y" , "f64", 0, 0, 0},
    field_entry{"delta_z" , "f64", 0, 0, 0},
    field_entry{"y_rot" , "f32", 0, 0, 0},
    field_entry{"x_rot" , "f32", 0, 0, 0},
    field_entry{"relatives" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 4> refrain_protocol_v777_play_clientbound_set_default_spawn_position_fields{
    field_entry{"dimension" , "identifier", 0, 0, 0},
    field_entry{"position" , "i64", 0, 0, 0},
    field_entry{"yaw" , "f32", 0, 0, 0},
    field_entry{"pitch" , "f32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_set_held_slot_fields{
    field_entry{"slot" , "u32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_set_chunk_cache_center_fields{
    field_entry{"chunk_x" , "i32", 0, 0, 0},
    field_entry{"chunk_z" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_set_chunk_cache_radius_fields{
    field_entry{"radius" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_set_time_fields{
    field_entry{"game_time" , "i64", 0, 0, 0},
    field_entry{"clock_updates" , "array<refrain::protocol::v777::play::clientbound::clock_update>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 0> refrain_protocol_v777_play_clientbound_bundle_delimiter_fields{
};
inline constexpr std::array<field_entry, 11> refrain_protocol_v777_play_clientbound_add_entity_fields{
    field_entry{"id" , "i32", 0, 0, 0},
    field_entry{"uuid" , "uuid", 0, 0, 0},
    field_entry{"type_" , "varint_id", 0, 0, 0},
    field_entry{"x" , "f64", 0, 0, 0},
    field_entry{"y" , "f64", 0, 0, 0},
    field_entry{"z" , "f64", 0, 0, 0},
    field_entry{"movement" , "lp_vec3", 0, 0, 0},
    field_entry{"x_rot" , "i8", 0, 0, 0},
    field_entry{"y_rot" , "i8", 0, 0, 0},
    field_entry{"y_head_rot" , "i8", 0, 0, 0},
    field_entry{"data" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_animate_fields{
    field_entry{"id" , "i32", 0, 0, 0},
    field_entry{"action" , "i8", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_award_stats_fields{
    field_entry{"payload" , "map<stat_entry,varint_id>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_play_clientbound_block_destruction_fields{
    field_entry{"id" , "i32", 0, 0, 0},
    field_entry{"pos" , "i64", 0, 0, 0},
    field_entry{"progress" , "i8", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_play_clientbound_block_entity_data_fields{
    field_entry{"get_pos" , "i64", 0, 0, 0},
    field_entry{"get_type" , "varint_id", 0, 0, 0},
    field_entry{"get_tag" , "nbt", 0, 0, 0},
};
inline constexpr std::array<field_entry, 4> refrain_protocol_v777_play_clientbound_block_event_fields{
    field_entry{"pos" , "i64", 0, 0, 0},
    field_entry{"b0" , "i8", 0, 0, 0},
    field_entry{"b1" , "i8", 0, 0, 0},
    field_entry{"block" , "varint_id", 0, 0, 0},
};
inline constexpr std::array<field_entry, 0> refrain_protocol_v777_play_clientbound_boss_event_fields{
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_chunks_biomes_fields{
    field_entry{"chunk_biome_data" , "array<refrain::protocol::v777::wire::wire_chunk_biome_data>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_clear_titles_fields{
    field_entry{"reset_times" , "bool", 0, 0, 0},
};
inline constexpr std::array<field_entry, 4> refrain_protocol_v777_play_clientbound_command_suggestions_fields{
    field_entry{"id" , "i32", 0, 0, 0},
    field_entry{"start" , "i32", 0, 0, 0},
    field_entry{"length" , "i32", 0, 0, 0},
    field_entry{"suggestions" , "array<refrain::protocol::v777::wire::wire_entry>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_commands_fields{
    field_entry{"tree" , "command_tree", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_container_close_fields{
    field_entry{"container_id" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 4> refrain_protocol_v777_play_clientbound_container_set_content_fields{
    field_entry{"container_id" , "i32", 0, 0, 0},
    field_entry{"state_id" , "i32", 0, 0, 0},
    field_entry{"items" , "array<item_stack>", 0, 0, 0},
    field_entry{"carried_item" , "item_stack", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_play_clientbound_container_set_data_fields{
    field_entry{"container_id" , "i32", 0, 0, 0},
    field_entry{"id" , "i16", 0, 0, 0},
    field_entry{"value" , "i16", 0, 0, 0},
};
inline constexpr std::array<field_entry, 4> refrain_protocol_v777_play_clientbound_container_set_slot_fields{
    field_entry{"container_id" , "i32", 0, 0, 0},
    field_entry{"state_id" , "i32", 0, 0, 0},
    field_entry{"slot" , "i16", 0, 0, 0},
    field_entry{"item_stack" , "item_stack", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_cookie_request_fields{
    field_entry{"key" , "identifier", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_cooldown_fields{
    field_entry{"cooldown_group" , "identifier", 0, 0, 0},
    field_entry{"duration" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_custom_chat_completions_fields{
    field_entry{"action" , "varint_id", 0, 0, 0},
    field_entry{"entries" , "array<string>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_custom_payload_fields{
    field_entry{"channel" , "identifier", 0, 0, 0},
    field_entry{"data" , "bytes", 0, 0, 0},
};
inline constexpr std::array<field_entry, 5> refrain_protocol_v777_play_clientbound_damage_event_fields{
    field_entry{"entity_id" , "i32", 0, 0, 0},
    field_entry{"source_type" , "i32", 0, 0, 0},
    field_entry{"field_2" , "optional<i32>", 0, 0, 0},
    field_entry{"field_3" , "optional<i32>", 0, 0, 0},
    field_entry{"source_position" , "optional<refrain::protocol::v777::wire::wire_optional_payload>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_debug_block_value_fields{
    field_entry{"block_pos" , "i64", 0, 0, 0},
    field_entry{"update" , "debug_subscription_update", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_debug_chunk_value_fields{
    field_entry{"chunk_pos" , "i64", 0, 0, 0},
    field_entry{"update" , "debug_subscription_update", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_debug_entity_value_fields{
    field_entry{"entity_id" , "i32", 0, 0, 0},
    field_entry{"update" , "debug_subscription_update", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_debug_event_fields{
    field_entry{"event_" , "debug_subscription_event", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_debug_sample_fields{
    field_entry{"sample" , "array<i64>", 0, 0, 0},
    field_entry{"debug_sample_type" , "varint_id", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_delete_chat_fields{
    field_entry{"message_signature" , "message_signature_packed", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_disconnect_fields{
    field_entry{"payload" , "text_component", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_disguised_chat_fields{
    field_entry{"message" , "text_component", 0, 0, 0},
    field_entry{"chat_type" , "refrain::protocol::v777::wire::wire_bound", 0, 0, 0},
};
inline constexpr std::array<field_entry, 5> refrain_protocol_v777_play_clientbound_entity_position_sync_fields{
    field_entry{"id" , "i32", 0, 0, 0},
    field_entry{"position" , "position_path", 0, 0, 0},
    field_entry{"y_rot" , "f32", 0, 0, 0},
    field_entry{"x_rot" , "f32", 0, 0, 0},
    field_entry{"on_ground" , "bool", 0, 0, 0},
};
inline constexpr std::array<field_entry, 8> refrain_protocol_v777_play_clientbound_explode_fields{
    field_entry{"center" , "refrain::protocol::v777::wire::wire_vec3", 0, 0, 0},
    field_entry{"radius" , "f32", 0, 0, 0},
    field_entry{"block_count" , "i32", 0, 0, 0},
    field_entry{"player_knockback" , "optional<refrain::protocol::v777::wire::wire_vec3>", 0, 0, 0},
    field_entry{"explosion_particle" , "particle_options", 0, 0, 0},
    field_entry{"explosion_sound" , "holder<refrain::protocol::v777::wire::wire_sound_event>", 0, 0, 0},
    field_entry{"block_particles" , "array<refrain::protocol::v777::wire::wire_weighted_entry>", 0, 0, 0},
    field_entry{"play_sound" , "bool", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_add_transient_block_fields{
    field_entry{"pos" , "i64", 0, 0, 0},
    field_entry{"block_state" , "varint_id", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_forget_level_chunk_fields{
    field_entry{"pos" , "i64", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_game_rule_values_fields{
    field_entry{"payload" , "map<identifier,string>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_game_test_highlight_pos_fields{
    field_entry{"absolute_pos" , "i64", 0, 0, 0},
    field_entry{"relative_pos" , "i64", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_play_clientbound_mount_screen_open_fields{
    field_entry{"container_id" , "i32", 0, 0, 0},
    field_entry{"inventory_columns" , "i32", 0, 0, 0},
    field_entry{"entity_id" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_hurt_animation_fields{
    field_entry{"id" , "i32", 0, 0, 0},
    field_entry{"yaw" , "f32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 4> refrain_protocol_v777_play_clientbound_level_chunk_with_light_fields{
    field_entry{"x" , "i32", 0, 0, 0},
    field_entry{"z" , "i32", 0, 0, 0},
    field_entry{"chunk_data" , "refrain::protocol::v777::wire::wire_clientbound_level_chunk_packet_data", 0, 0, 0},
    field_entry{"light_data" , "refrain::protocol::v777::wire::wire_light_data", 0, 0, 0},
};
inline constexpr std::array<field_entry, 4> refrain_protocol_v777_play_clientbound_level_event_fields{
    field_entry{"type_" , "i32", 0, 0, 0},
    field_entry{"pos" , "i64", 0, 0, 0},
    field_entry{"data" , "i32", 0, 0, 0},
    field_entry{"global_event" , "bool", 0, 0, 0},
};
inline constexpr std::array<field_entry, 14> refrain_protocol_v777_play_clientbound_level_particles_fields{
    field_entry{"particle" , "particle_options", 0, 0, 0},
    field_entry{"override_limiter" , "bool", 0, 0, 0},
    field_entry{"always_show" , "bool", 0, 0, 0},
    field_entry{"x" , "f64", 0, 0, 0},
    field_entry{"y" , "f64", 0, 0, 0},
    field_entry{"z" , "f64", 0, 0, 0},
    field_entry{"x_dist" , "f32", 0, 0, 0},
    field_entry{"y_dist" , "f32", 0, 0, 0},
    field_entry{"z_dist" , "f32", 0, 0, 0},
    field_entry{"x_max_speed" , "f32", 0, 0, 0},
    field_entry{"y_max_speed" , "f32", 0, 0, 0},
    field_entry{"z_max_speed" , "f32", 0, 0, 0},
    field_entry{"count" , "i32", 0, 0, 0},
    field_entry{"randomization_type" , "varint_id", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_play_clientbound_light_update_fields{
    field_entry{"x" , "i32", 0, 0, 0},
    field_entry{"z" , "i32", 0, 0, 0},
    field_entry{"light_data" , "refrain::protocol::v777::wire::wire_light_data", 0, 0, 0},
};
inline constexpr std::array<field_entry, 0> refrain_protocol_v777_play_clientbound_low_disk_space_warning_fields{
};
inline constexpr std::array<field_entry, 5> refrain_protocol_v777_play_clientbound_map_item_data_fields{
    field_entry{"map_id" , "i32", 0, 0, 0},
    field_entry{"scale" , "i8", 0, 0, 0},
    field_entry{"locked" , "bool", 0, 0, 0},
    field_entry{"decorations" , "optional<array<refrain::protocol::v777::wire::wire_map_decoration>>", 0, 0, 0},
    field_entry{"color_patch" , "map_patch", 0, 0, 0},
};
inline constexpr std::array<field_entry, 6> refrain_protocol_v777_play_clientbound_merchant_offers_fields{
    field_entry{"container_id" , "i32", 0, 0, 0},
    field_entry{"offers" , "array<merchant_offer>", 0, 0, 0},
    field_entry{"villager_level" , "i32", 0, 0, 0},
    field_entry{"villager_xp" , "i32", 0, 0, 0},
    field_entry{"show_progress" , "bool", 0, 0, 0},
    field_entry{"can_restock" , "bool", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_move_entity_pos_fields{
    field_entry{"entity_id" , "varint_id", 0, 0, 0},
    field_entry{"delta" , "vec_delta", 0, 0, 0},
};
inline constexpr std::array<field_entry, 4> refrain_protocol_v777_play_clientbound_move_entity_pos_rot_fields{
    field_entry{"entity_id" , "varint_id", 0, 0, 0},
    field_entry{"delta" , "vec_delta", 0, 0, 0},
    field_entry{"y_rot" , "i8", 0, 0, 0},
    field_entry{"x_rot" , "i8", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_move_minecart_along_track_fields{
    field_entry{"entity_id" , "i32", 0, 0, 0},
    field_entry{"lerp_steps" , "array<refrain::protocol::v777::wire::wire_lerp_steps>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 4> refrain_protocol_v777_play_clientbound_move_entity_rot_fields{
    field_entry{"entity_id" , "varint_id", 0, 0, 0},
    field_entry{"on_ground" , "bool", 0, 0, 0},
    field_entry{"y_rot" , "i8", 0, 0, 0},
    field_entry{"x_rot" , "i8", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_move_vehicle_fields{
    field_entry{"payload" , "refrain::protocol::v777::wire::wire_position_and_rotation", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_open_book_fields{
    field_entry{"hand" , "varint_id", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_play_clientbound_open_screen_fields{
    field_entry{"get_container_id" , "i32", 0, 0, 0},
    field_entry{"get_type" , "varint_id", 0, 0, 0},
    field_entry{"get_title" , "text_component", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_open_sign_editor_fields{
    field_entry{"pos" , "i64", 0, 0, 0},
    field_entry{"slot" , "varint_id", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_ping_fields{
    field_entry{"id" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_pong_response_fields{
    field_entry{"time" , "i64", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_place_ghost_recipe_fields{
    field_entry{"container_id" , "i32", 0, 0, 0},
    field_entry{"recipe_display" , "recipe_display", 0, 0, 0},
};
inline constexpr std::array<field_entry, 8> refrain_protocol_v777_play_clientbound_player_chat_fields{
    field_entry{"global_index" , "i32", 0, 0, 0},
    field_entry{"sender" , "uuid", 0, 0, 0},
    field_entry{"index" , "i32", 0, 0, 0},
    field_entry{"signature" , "optional<refrain::protocol::v777::wire::wire_message_signature>", 0, 0, 0},
    field_entry{"body" , "refrain::protocol::v777::wire::wire_body", 0, 0, 0},
    field_entry{"unsigned_content" , "optional<text_component>", 0, 0, 0},
    field_entry{"filter_mask" , "filter_mask", 0, 0, 0},
    field_entry{"chat_type" , "refrain::protocol::v777::wire::wire_bound", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_player_combat_end_fields{
    field_entry{"duration" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 0> refrain_protocol_v777_play_clientbound_player_combat_enter_fields{
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_player_combat_kill_fields{
    field_entry{"player_id" , "i32", 0, 0, 0},
    field_entry{"message" , "text_component", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_player_info_remove_fields{
    field_entry{"profile_ids" , "array<uuid>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_player_info_update_fields{
    field_entry{"payload" , "player_info_update", 0, 0, 0},
};
inline constexpr std::array<field_entry, 5> refrain_protocol_v777_play_clientbound_player_look_at_fields{
    field_entry{"from_anchor" , "varint_id", 0, 0, 0},
    field_entry{"x" , "f64", 0, 0, 0},
    field_entry{"y" , "f64", 0, 0, 0},
    field_entry{"z" , "f64", 0, 0, 0},
    field_entry{"at_entity" , "optional<refrain::protocol::v777::wire::wire_at_entity_payload>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 4> refrain_protocol_v777_play_clientbound_player_rotation_fields{
    field_entry{"y_rot" , "f32", 0, 0, 0},
    field_entry{"relative_y" , "bool", 0, 0, 0},
    field_entry{"x_rot" , "f32", 0, 0, 0},
    field_entry{"relative_x" , "bool", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_recipe_book_add_fields{
    field_entry{"entries" , "array<refrain::protocol::v777::wire::wire_entry_2>", 0, 0, 0},
    field_entry{"replace" , "bool", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_recipe_book_remove_fields{
    field_entry{"recipes" , "array<refrain::protocol::v777::wire::wire_recipe_display_id>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_recipe_book_settings_fields{
    field_entry{"book_settings" , "refrain::protocol::v777::wire::wire_book_settings", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_remove_entities_fields{
    field_entry{"entity_ids" , "array<varint_id>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_remove_mob_effect_fields{
    field_entry{"entity_id" , "i32", 0, 0, 0},
    field_entry{"effect" , "varint_id", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_reset_score_fields{
    field_entry{"owner" , "string", 0, 0, 0},
    field_entry{"objective_name" , "optional<string>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_resource_pack_pop_fields{
    field_entry{"id" , "optional<uuid>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 5> refrain_protocol_v777_play_clientbound_resource_pack_push_fields{
    field_entry{"id" , "uuid", 0, 0, 0},
    field_entry{"url" , "string", 0, 0, 0},
    field_entry{"hash" , "string", 0, 0, 0},
    field_entry{"required" , "bool", 0, 0, 0},
    field_entry{"prompt" , "optional<text_component>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_post_effects_fields{
    field_entry{"post_effects" , "array<identifier>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_respawn_fields{
    field_entry{"common_player_spawn_info" , "refrain::protocol::v777::wire::wire_common_player_spawn_info", 0, 0, 0},
    field_entry{"data_to_keep" , "i8", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_rotate_head_fields{
    field_entry{"entity_id" , "i32", 0, 0, 0},
    field_entry{"y_head_rot" , "i8", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_section_blocks_update_fields{
    field_entry{"section_pos" , "i64", 0, 0, 0},
    field_entry{"positions" , "array<i64>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_select_advancements_tab_fields{
    field_entry{"tab" , "optional<identifier>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_server_data_fields{
    field_entry{"motd" , "text_component", 0, 0, 0},
    field_entry{"icon_bytes" , "optional<bytes>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_set_action_bar_text_fields{
    field_entry{"text" , "text_component", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_set_border_center_fields{
    field_entry{"new_center_x" , "f64", 0, 0, 0},
    field_entry{"new_center_z" , "f64", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_play_clientbound_set_border_lerp_size_fields{
    field_entry{"old_size" , "f64", 0, 0, 0},
    field_entry{"new_size" , "f64", 0, 0, 0},
    field_entry{"lerp_time" , "i64", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_set_border_size_fields{
    field_entry{"size" , "f64", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_set_border_warning_delay_fields{
    field_entry{"warning_delay" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_set_border_warning_distance_fields{
    field_entry{"warning_blocks" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_set_camera_fields{
    field_entry{"camera_id" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_set_cursor_item_fields{
    field_entry{"contents" , "item_stack", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_set_display_objective_fields{
    field_entry{"slot" , "varint_id", 0, 0, 0},
    field_entry{"objective_name" , "string", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_set_entity_data_fields{
    field_entry{"entity_id" , "varint_id", 0, 0, 0},
    field_entry{"values" , "entity_metadata", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_set_entity_link_fields{
    field_entry{"source_id" , "i32", 0, 0, 0},
    field_entry{"dest_id" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_set_entity_motion_fields{
    field_entry{"id" , "i32", 0, 0, 0},
    field_entry{"movement" , "lp_vec3", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_set_equipment_fields{
    field_entry{"entries" , "array<refrain::protocol::v777::wire::wire_entries_entry>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_play_clientbound_set_experience_fields{
    field_entry{"experience_progress" , "f32", 0, 0, 0},
    field_entry{"experience_level" , "i32", 0, 0, 0},
    field_entry{"total_experience" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_play_clientbound_set_health_fields{
    field_entry{"health" , "f32", 0, 0, 0},
    field_entry{"food" , "i32", 0, 0, 0},
    field_entry{"saturation" , "f32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_set_objective_fields{
    field_entry{"payload" , "objective_update", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_set_passengers_fields{
    field_entry{"vehicle" , "i32", 0, 0, 0},
    field_entry{"passengers" , "array<i32>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_set_player_inventory_fields{
    field_entry{"slot" , "i32", 0, 0, 0},
    field_entry{"contents" , "item_stack", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_set_player_team_fields{
    field_entry{"payload" , "team_update", 0, 0, 0},
};
inline constexpr std::array<field_entry, 5> refrain_protocol_v777_play_clientbound_set_score_fields{
    field_entry{"owner" , "string", 0, 0, 0},
    field_entry{"objective_name" , "string", 0, 0, 0},
    field_entry{"score" , "i32", 0, 0, 0},
    field_entry{"display" , "optional<text_component>", 0, 0, 0},
    field_entry{"number_format" , "optional<nbt>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_set_simulation_distance_fields{
    field_entry{"simulation_distance" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_set_subtitle_text_fields{
    field_entry{"text" , "text_component", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_set_title_text_fields{
    field_entry{"text" , "text_component", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_play_clientbound_set_titles_animation_fields{
    field_entry{"fade_in" , "i32", 0, 0, 0},
    field_entry{"stay" , "i32", 0, 0, 0},
    field_entry{"fade_out" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 6> refrain_protocol_v777_play_clientbound_sound_entity_fields{
    field_entry{"sound" , "holder<refrain::protocol::v777::wire::wire_sound_event>", 0, 0, 0},
    field_entry{"source" , "varint_id", 0, 0, 0},
    field_entry{"id" , "i32", 0, 0, 0},
    field_entry{"volume" , "f32", 0, 0, 0},
    field_entry{"pitch" , "f32", 0, 0, 0},
    field_entry{"seed" , "i64", 0, 0, 0},
};
inline constexpr std::array<field_entry, 8> refrain_protocol_v777_play_clientbound_sound_fields{
    field_entry{"sound" , "holder<refrain::protocol::v777::wire::wire_sound_event>", 0, 0, 0},
    field_entry{"source" , "varint_id", 0, 0, 0},
    field_entry{"x" , "i32", 0, 0, 0},
    field_entry{"y" , "i32", 0, 0, 0},
    field_entry{"z" , "i32", 0, 0, 0},
    field_entry{"volume" , "f32", 0, 0, 0},
    field_entry{"pitch" , "f32", 0, 0, 0},
    field_entry{"seed" , "i64", 0, 0, 0},
};
inline constexpr std::array<field_entry, 0> refrain_protocol_v777_play_clientbound_start_configuration_fields{
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_stop_sound_fields{
    field_entry{"payload" , "sound_selector", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_store_cookie_fields{
    field_entry{"key" , "identifier", 0, 0, 0},
    field_entry{"payload" , "bytes", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_play_clientbound_swing_animation_fields{
    field_entry{"entity_id" , "i32", 0, 0, 0},
    field_entry{"hand" , "varint_id", 0, 0, 0},
    field_entry{"animation" , "refrain::protocol::v777::wire::wire_swing_animation", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_system_chat_fields{
    field_entry{"content" , "text_component", 0, 0, 0},
    field_entry{"overlay" , "bool", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_tab_list_fields{
    field_entry{"header" , "text_component", 0, 0, 0},
    field_entry{"footer" , "text_component", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_tag_query_fields{
    field_entry{"transaction_id" , "i32", 0, 0, 0},
    field_entry{"tag" , "nbt", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_play_clientbound_take_item_entity_fields{
    field_entry{"item_id" , "i32", 0, 0, 0},
    field_entry{"player_id" , "i32", 0, 0, 0},
    field_entry{"amount" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 4> refrain_protocol_v777_play_clientbound_teleport_entity_fields{
    field_entry{"id" , "i32", 0, 0, 0},
    field_entry{"change" , "refrain::protocol::v777::wire::wire_position_move_rotation", 0, 0, 0},
    field_entry{"relatives" , "i32", 0, 0, 0},
    field_entry{"on_ground" , "bool", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_test_instance_block_status_fields{
    field_entry{"status" , "text_component", 0, 0, 0},
    field_entry{"size" , "optional<refrain::protocol::v777::wire::wire_vec3i>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_ticking_state_fields{
    field_entry{"tick_rate" , "f32", 0, 0, 0},
    field_entry{"is_frozen" , "bool", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_ticking_step_fields{
    field_entry{"tick_steps" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_transfer_fields{
    field_entry{"host" , "string", 0, 0, 0},
    field_entry{"port" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 5> refrain_protocol_v777_play_clientbound_update_advancements_fields{
    field_entry{"should_reset" , "bool", 0, 0, 0},
    field_entry{"added" , "array<refrain::protocol::v777::wire::wire_added>", 0, 0, 0},
    field_entry{"removed" , "array<identifier>", 0, 0, 0},
    field_entry{"progress" , "map<identifier,advancement_progress>", 0, 0, 0},
    field_entry{"show_advancements" , "bool", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_update_attributes_fields{
    field_entry{"get_entity_id" , "i32", 0, 0, 0},
    field_entry{"get_values" , "array<refrain::protocol::v777::wire::wire_get_values>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 5> refrain_protocol_v777_play_clientbound_update_mob_effect_fields{
    field_entry{"entity_id" , "i32", 0, 0, 0},
    field_entry{"effect" , "varint_id", 0, 0, 0},
    field_entry{"effect_amplifier" , "i32", 0, 0, 0},
    field_entry{"effect_duration_ticks" , "i32", 0, 0, 0},
    field_entry{"flags_" , "i8", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_update_recipes_fields{
    field_entry{"item_sets" , "map<identifier,array<varint_id>>", 0, 0, 0},
    field_entry{"stonecutter_recipes" , "single_input_set", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_update_tags_fields{
    field_entry{"tags" , "map<identifier,refrain::protocol::v777::wire::wire_network_payload>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_clientbound_projectile_power_fields{
    field_entry{"id" , "i32", 0, 0, 0},
    field_entry{"acceleration_power" , "f64", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_custom_report_details_fields{
    field_entry{"details" , "map<string,string>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_server_links_fields{
    field_entry{"links" , "array<refrain::protocol::v777::wire::wire_untrusted_entry>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_waypoint_fields{
    field_entry{"payload" , "tracked_waypoint", 0, 0, 0},
};
inline constexpr std::array<field_entry, 0> refrain_protocol_v777_play_clientbound_clear_dialog_fields{
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_clientbound_show_dialog_fields{
    field_entry{"dialog" , "holder<nbt>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 6> refrain_protocol_v777_play_serverbound_accept_teleportation_fields{
    field_entry{"id" , "u32", 0, 0, 0},
    field_entry{"x" , "f64", 0, 0, 0},
    field_entry{"y" , "f64", 0, 0, 0},
    field_entry{"z" , "f64", 0, 0, 0},
    field_entry{"y_rot" , "f32", 0, 0, 0},
    field_entry{"x_rot" , "f32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_serverbound_chat_command_fields{
    field_entry{"command" , "string", 0, 0, 0},
};
inline constexpr std::array<field_entry, 7> refrain_protocol_v777_play_serverbound_chat_fields{
    field_entry{"message" , "string", 0, 0, 0},
    field_entry{"timestamp" , "i64", 0, 0, 0},
    field_entry{"salt" , "i64", 0, 0, 0},
    field_entry{"signature" , "optional<bytes>", 0, 0, 0},
    field_entry{"offset" , "u32", 0, 0, 0},
    field_entry{"acknowledged" , "bytes", 0, 0, 0},
    field_entry{"checksum" , "i8", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_serverbound_chunk_batch_received_fields{
    field_entry{"desired_chunks" , "f32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_serverbound_client_information_fields{
    field_entry{"information" , "refrain::protocol::v777::common::client_information_data", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_serverbound_keep_alive_fields{
    field_entry{"id" , "i64", 0, 0, 0},
};
inline constexpr std::array<field_entry, 4> refrain_protocol_v777_play_serverbound_move_player_pos_fields{
    field_entry{"x" , "f64", 0, 0, 0},
    field_entry{"y" , "f64", 0, 0, 0},
    field_entry{"z" , "f64", 0, 0, 0},
    field_entry{"flags" , "u8", 0, 0, 0},
};
inline constexpr std::array<field_entry, 6> refrain_protocol_v777_play_serverbound_move_player_pos_rot_fields{
    field_entry{"x" , "f64", 0, 0, 0},
    field_entry{"y" , "f64", 0, 0, 0},
    field_entry{"z" , "f64", 0, 0, 0},
    field_entry{"y_rot" , "f32", 0, 0, 0},
    field_entry{"x_rot" , "f32", 0, 0, 0},
    field_entry{"flags" , "u8", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_play_serverbound_move_player_rot_fields{
    field_entry{"y_rot" , "f32", 0, 0, 0},
    field_entry{"x_rot" , "f32", 0, 0, 0},
    field_entry{"flags" , "u8", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_serverbound_move_player_status_only_fields{
    field_entry{"flags" , "u8", 0, 0, 0},
};
inline constexpr std::array<field_entry, 4> refrain_protocol_v777_play_serverbound_player_action_fields{
    field_entry{"action" , "u32", 0, 0, 0},
    field_entry{"position" , "i64", 0, 0, 0},
    field_entry{"direction" , "u8", 0, 0, 0},
    field_entry{"sequence" , "u32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 0> refrain_protocol_v777_play_serverbound_player_loaded_fields{
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_serverbound_set_carried_item_fields{
    field_entry{"slot" , "i16", 0, 0, 0},
};
inline constexpr std::array<field_entry, 9> refrain_protocol_v777_play_serverbound_use_item_on_fields{
    field_entry{"hand" , "u32", 0, 0, 0},
    field_entry{"position" , "i64", 0, 0, 0},
    field_entry{"face" , "u32", 0, 0, 0},
    field_entry{"click_x" , "f32", 0, 0, 0},
    field_entry{"click_y" , "f32", 0, 0, 0},
    field_entry{"click_z" , "f32", 0, 0, 0},
    field_entry{"inside" , "bool", 0, 0, 0},
    field_entry{"world_border" , "bool", 0, 0, 0},
    field_entry{"sequence" , "u32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_serverbound_attack_fields{
    field_entry{"entity_id" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_serverbound_block_entity_tag_query_fields{
    field_entry{"transaction_id" , "i32", 0, 0, 0},
    field_entry{"pos" , "i64", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_serverbound_bundle_item_selected_fields{
    field_entry{"slot_id" , "i32", 0, 0, 0},
    field_entry{"selected_item_index" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_serverbound_change_difficulty_fields{
    field_entry{"difficulty" , "varint_id", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_serverbound_change_game_mode_fields{
    field_entry{"mode" , "varint_id", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_serverbound_chat_ack_fields{
    field_entry{"offset" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 5> refrain_protocol_v777_play_serverbound_chat_command_signed_fields{
    field_entry{"command" , "string", 0, 0, 0},
    field_entry{"time_stamp" , "i64", 0, 0, 0},
    field_entry{"salt" , "i64", 0, 0, 0},
    field_entry{"argument_signatures" , "refrain::protocol::v777::wire::wire_argument_signatures", 0, 0, 0},
    field_entry{"last_seen_messages" , "refrain::protocol::v777::wire::wire_update", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_serverbound_chat_session_update_fields{
    field_entry{"session_id" , "uuid", 0, 0, 0},
    field_entry{"profile_public_key" , "refrain::protocol::v777::wire::wire_data", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_serverbound_client_command_fields{
    field_entry{"action" , "varint_id", 0, 0, 0},
};
inline constexpr std::array<field_entry, 0> refrain_protocol_v777_play_serverbound_client_tick_end_fields{
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_serverbound_command_suggestion_fields{
    field_entry{"id" , "i32", 0, 0, 0},
    field_entry{"command" , "string", 0, 0, 0},
};
inline constexpr std::array<field_entry, 0> refrain_protocol_v777_play_serverbound_configuration_acknowledged_fields{
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_serverbound_container_button_click_fields{
    field_entry{"container_id" , "i32", 0, 0, 0},
    field_entry{"button_id" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_serverbound_container_click_fields{
    field_entry{"payload" , "container_click_data", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_serverbound_container_close_fields{
    field_entry{"container_id" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_play_serverbound_container_slot_state_changed_fields{
    field_entry{"slot_id" , "i32", 0, 0, 0},
    field_entry{"container_id" , "i32", 0, 0, 0},
    field_entry{"new_state" , "bool", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_serverbound_cookie_response_fields{
    field_entry{"key" , "identifier", 0, 0, 0},
    field_entry{"payload" , "optional<bytes>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_serverbound_custom_payload_fields{
    field_entry{"channel" , "identifier", 0, 0, 0},
    field_entry{"data" , "bytes", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_serverbound_debug_subscription_request_fields{
    field_entry{"payload" , "array<varint_id>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_play_serverbound_edit_book_fields{
    field_entry{"slot" , "i32", 0, 0, 0},
    field_entry{"pages" , "array<string>", 0, 0, 0},
    field_entry{"title" , "optional<string>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_serverbound_entity_tag_query_fields{
    field_entry{"transaction_id" , "i32", 0, 0, 0},
    field_entry{"entity_id" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 4> refrain_protocol_v777_play_serverbound_interact_fields{
    field_entry{"entity_id" , "i32", 0, 0, 0},
    field_entry{"hand" , "varint_id", 0, 0, 0},
    field_entry{"location" , "lp_vec3", 0, 0, 0},
    field_entry{"using_secondary_action" , "bool", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_play_serverbound_jigsaw_generate_fields{
    field_entry{"pos" , "i64", 0, 0, 0},
    field_entry{"levels" , "i32", 0, 0, 0},
    field_entry{"keep_jigsaws" , "bool", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_serverbound_lock_difficulty_fields{
    field_entry{"locked" , "bool", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_serverbound_move_vehicle_fields{
    field_entry{"moving_to" , "refrain::protocol::v777::wire::wire_position_and_rotation", 0, 0, 0},
    field_entry{"on_ground" , "bool", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_serverbound_paddle_boat_fields{
    field_entry{"left" , "bool", 0, 0, 0},
    field_entry{"right" , "bool", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_serverbound_pick_item_from_block_fields{
    field_entry{"pos" , "i64", 0, 0, 0},
    field_entry{"include_data" , "bool", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_serverbound_pick_item_from_entity_fields{
    field_entry{"id" , "i32", 0, 0, 0},
    field_entry{"include_data" , "bool", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_serverbound_ping_request_fields{
    field_entry{"time" , "i64", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_play_serverbound_place_recipe_fields{
    field_entry{"container_id" , "i32", 0, 0, 0},
    field_entry{"recipe" , "refrain::protocol::v777::wire::wire_recipe_display_id", 0, 0, 0},
    field_entry{"use_max_items" , "bool", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_serverbound_player_abilities_fields{
    field_entry{"is_flying" , "i8", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_play_serverbound_player_command_fields{
    field_entry{"id" , "i32", 0, 0, 0},
    field_entry{"action" , "varint_id", 0, 0, 0},
    field_entry{"data" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_serverbound_player_input_fields{
    field_entry{"input" , "i8", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_serverbound_pong_fields{
    field_entry{"id" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 0> refrain_protocol_v777_play_serverbound_punch_fields{
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_play_serverbound_recipe_book_change_settings_fields{
    field_entry{"book_type" , "varint_id", 0, 0, 0},
    field_entry{"is_open" , "bool", 0, 0, 0},
    field_entry{"is_filtering" , "bool", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_serverbound_recipe_book_seen_recipe_fields{
    field_entry{"recipe" , "refrain::protocol::v777::wire::wire_recipe_display_id", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_serverbound_rename_item_fields{
    field_entry{"name" , "string", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_serverbound_resource_pack_fields{
    field_entry{"id" , "uuid", 0, 0, 0},
    field_entry{"action" , "varint_id", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_serverbound_seen_advancements_fields{
    field_entry{"payload" , "advancement_seen", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_serverbound_select_trade_fields{
    field_entry{"item" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_serverbound_set_beacon_fields{
    field_entry{"primary" , "optional<u32>", 0, 0, 0},
    field_entry{"secondary" , "optional<u32>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 4> refrain_protocol_v777_play_serverbound_set_command_block_fields{
    field_entry{"pos" , "i64", 0, 0, 0},
    field_entry{"command" , "string", 0, 0, 0},
    field_entry{"mode" , "varint_id", 0, 0, 0},
    field_entry{"track_output" , "i8", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_play_serverbound_set_command_minecart_fields{
    field_entry{"entity" , "i32", 0, 0, 0},
    field_entry{"command" , "string", 0, 0, 0},
    field_entry{"track_output" , "bool", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_serverbound_set_creative_mode_slot_fields{
    field_entry{"slot_num" , "i16", 0, 0, 0},
    field_entry{"item_stack" , "item_stack", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_serverbound_set_game_rule_fields{
    field_entry{"entries" , "array<refrain::protocol::v777::wire::wire_entry_4>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 8> refrain_protocol_v777_play_serverbound_set_jigsaw_block_fields{
    field_entry{"pos" , "i64", 0, 0, 0},
    field_entry{"name" , "identifier", 0, 0, 0},
    field_entry{"target" , "identifier", 0, 0, 0},
    field_entry{"pool" , "identifier", 0, 0, 0},
    field_entry{"final_state" , "string", 0, 0, 0},
    field_entry{"joint" , "string", 0, 0, 0},
    field_entry{"selection_priority" , "i32", 0, 0, 0},
    field_entry{"placement_priority" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 16> refrain_protocol_v777_play_serverbound_set_structure_block_fields{
    field_entry{"pos" , "i64", 0, 0, 0},
    field_entry{"update_type" , "varint_id", 0, 0, 0},
    field_entry{"mode" , "varint_id", 0, 0, 0},
    field_entry{"name" , "string", 0, 0, 0},
    field_entry{"offset" , "i8", 0, 0, 0},
    field_entry{"size" , "i8", 0, 0, 0},
    field_entry{"mirror" , "i8", 0, 0, 0},
    field_entry{"rotation" , "i8", 0, 0, 0},
    field_entry{"data" , "i8", 0, 0, 0},
    field_entry{"integrity" , "i8", 0, 0, 0},
    field_entry{"mirror_2" , "varint_id", 0, 0, 0},
    field_entry{"rotation_2" , "varint_id", 0, 0, 0},
    field_entry{"data_2" , "string", 0, 0, 0},
    field_entry{"integrity_2" , "f32", 0, 0, 0},
    field_entry{"seed" , "i64", 0, 0, 0},
    field_entry{"field_15" , "i8", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_play_serverbound_set_test_block_fields{
    field_entry{"position" , "i64", 0, 0, 0},
    field_entry{"mode" , "varint_id", 0, 0, 0},
    field_entry{"message" , "string", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_play_serverbound_sign_update_fields{
    field_entry{"pos" , "i64", 0, 0, 0},
    field_entry{"lines" , "array<string>", 0, 0, 0},
    field_entry{"slot" , "varint_id", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_serverbound_spectator_action_fields{
    field_entry{"spectate_entity_id" , "optional<i32>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_play_serverbound_teleport_to_entity_fields{
    field_entry{"uuid" , "uuid", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_play_serverbound_test_instance_block_action_fields{
    field_entry{"pos" , "i64", 0, 0, 0},
    field_entry{"action" , "varint_id", 0, 0, 0},
    field_entry{"data" , "refrain::protocol::v777::wire::wire_data_3", 0, 0, 0},
};
inline constexpr std::array<field_entry, 4> refrain_protocol_v777_play_serverbound_use_item_fields{
    field_entry{"hand" , "varint_id", 0, 0, 0},
    field_entry{"sequence" , "i32", 0, 0, 0},
    field_entry{"y_rot" , "f32", 0, 0, 0},
    field_entry{"x_rot" , "f32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_play_serverbound_custom_click_action_fields{
    field_entry{"id" , "identifier", 0, 0, 0},
    field_entry{"payload" , "nbt", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_status_clientbound_status_response_fields{
    field_entry{"json" , "string", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_status_clientbound_pong_response_fields{
    field_entry{"time" , "i64", 0, 0, 0},
};
inline constexpr std::array<field_entry, 0> refrain_protocol_v777_status_serverbound_status_request_fields{
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_status_serverbound_ping_request_fields{
    field_entry{"time" , "i64", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_wire_wire_at_entity_payload_fields{
    field_entry{"entity" , "i32", 0, 0, 0},
    field_entry{"to_anchor" , "varint_id", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_wire_wire_entries_entry_fields{
    field_entry{"field_0" , "i8", 0, 0, 0},
    field_entry{"field_1" , "item_stack", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_wire_wire_message_signature_fields{
    field_entry{"field_0" , "bytes", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_wire_wire_optional_payload_fields{
    field_entry{"field_0" , "f64", 0, 0, 0},
    field_entry{"field_1" , "f64", 0, 0, 0},
    field_entry{"field_2" , "f64", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_wire_wire_attribute_snapshot_fields{
    field_entry{"id" , "identifier", 0, 0, 0},
    field_entry{"amount" , "f64", 0, 0, 0},
    field_entry{"operation" , "varint_id", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_wire_wire_get_values_fields{
    field_entry{"attribute" , "varint_id", 0, 0, 0},
    field_entry{"base" , "f64", 0, 0, 0},
    field_entry{"modifiers" , "array<refrain::protocol::v777::wire::wire_attribute_snapshot>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_wire_wire_entry_3_fields{
    field_entry{"name" , "string", 0, 0, 0},
    field_entry{"signature" , "refrain::protocol::v777::wire::wire_message_signature", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_wire_wire_argument_signatures_fields{
    field_entry{"entries" , "array<refrain::protocol::v777::wire::wire_entry_3>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_wire_wire_update_fields{
    field_entry{"offset" , "i32", 0, 0, 0},
    field_entry{"acknowledged" , "bytes", 0, 0, 0},
    field_entry{"checksum" , "i8", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_wire_wire_data_fields{
    field_entry{"expires_at" , "i64", 0, 0, 0},
    field_entry{"key" , "bytes", 0, 0, 0},
    field_entry{"key_signature" , "bytes", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_wire_wire_entry_4_fields{
    field_entry{"game_rule_key" , "identifier", 0, 0, 0},
    field_entry{"value" , "string", 0, 0, 0},
};
inline constexpr std::array<field_entry, 6> refrain_protocol_v777_wire_wire_data_3_fields{
    field_entry{"test" , "optional<identifier>", 0, 0, 0},
    field_entry{"size" , "refrain::protocol::v777::wire::wire_vec3i", 0, 0, 0},
    field_entry{"rotation" , "varint_id", 0, 0, 0},
    field_entry{"ignore_entities" , "bool", 0, 0, 0},
    field_entry{"status" , "varint_id", 0, 0, 0},
    field_entry{"error_message" , "optional<text_component>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_wire_wire_untrusted_entry_fields{
    field_entry{"type_" , "either<varint_id,text_component>", 0, 0, 0},
    field_entry{"link" , "string", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_wire_wire_chunk_biome_data_fields{
    field_entry{"pos" , "i64", 0, 0, 0},
    field_entry{"buffer" , "bytes", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_wire_wire_entry_fields{
    field_entry{"text" , "string", 0, 0, 0},
    field_entry{"tooltip" , "optional<text_component>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_wire_wire_chat_type_decoration_fields{
    field_entry{"translation_key" , "string", 0, 0, 0},
    field_entry{"parameters" , "array<varint_id>", 0, 0, 0},
    field_entry{"style" , "nbt", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_wire_wire_chat_type_fields{
    field_entry{"chat" , "refrain::protocol::v777::wire::wire_chat_type_decoration", 0, 0, 0},
    field_entry{"narration" , "refrain::protocol::v777::wire::wire_chat_type_decoration", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_wire_wire_bound_fields{
    field_entry{"chat_type" , "holder<refrain::protocol::v777::wire::wire_chat_type>", 0, 0, 0},
    field_entry{"name" , "text_component", 0, 0, 0},
    field_entry{"target_name" , "optional<text_component>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_wire_wire_packed_registry_entry_fields{
    field_entry{"id" , "identifier", 0, 0, 0},
    field_entry{"data" , "optional<nbt>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_wire_wire_sound_event_fields{
    field_entry{"location" , "identifier", 0, 0, 0},
    field_entry{"fixed_range" , "optional<f32>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_wire_wire_explosion_particle_info_fields{
    field_entry{"particle" , "particle_options", 0, 0, 0},
    field_entry{"scaling" , "f32", 0, 0, 0},
    field_entry{"speed" , "f32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 4> refrain_protocol_v777_wire_wire_block_entities_data_fields{
    field_entry{"packed_xz" , "i8", 0, 0, 0},
    field_entry{"y" , "i16", 0, 0, 0},
    field_entry{"type_" , "varint_id", 0, 0, 0},
    field_entry{"tag" , "nbt", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_wire_wire_clientbound_level_chunk_packet_data_fields{
    field_entry{"heightmaps" , "map<varint_id,array<i64>>", 0, 0, 0},
    field_entry{"buffer" , "bytes", 0, 0, 0},
    field_entry{"block_entities_data" , "array<refrain::protocol::v777::wire::wire_block_entities_data>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 6> refrain_protocol_v777_wire_wire_light_data_fields{
    field_entry{"sky_y_mask" , "bytes", 0, 0, 0},
    field_entry{"block_y_mask" , "bytes", 0, 0, 0},
    field_entry{"empty_sky_y_mask" , "bytes", 0, 0, 0},
    field_entry{"empty_block_y_mask" , "bytes", 0, 0, 0},
    field_entry{"sky_updates" , "array<bytes>", 0, 0, 0},
    field_entry{"block_updates" , "array<bytes>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_wire_wire_global_pos_fields{
    field_entry{"dimension" , "identifier", 0, 0, 0},
    field_entry{"pos" , "i64", 0, 0, 0},
};
inline constexpr std::array<field_entry, 10> refrain_protocol_v777_wire_wire_common_player_spawn_info_fields{
    field_entry{"dimension_type" , "varint_id", 0, 0, 0},
    field_entry{"dimension" , "identifier", 0, 0, 0},
    field_entry{"seed" , "i64", 0, 0, 0},
    field_entry{"game_type" , "varint_id", 0, 0, 0},
    field_entry{"previous_game_type" , "optional<u32>", 0, 0, 0},
    field_entry{"is_debug" , "bool", 0, 0, 0},
    field_entry{"is_flat" , "bool", 0, 0, 0},
    field_entry{"last_death_location" , "optional<refrain::protocol::v777::wire::wire_global_pos>", 0, 0, 0},
    field_entry{"portal_cooldown" , "i32", 0, 0, 0},
    field_entry{"sea_level" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 5> refrain_protocol_v777_wire_wire_map_decoration_fields{
    field_entry{"type_" , "varint_id", 0, 0, 0},
    field_entry{"x" , "i8", 0, 0, 0},
    field_entry{"y" , "i8", 0, 0, 0},
    field_entry{"rot" , "i8", 0, 0, 0},
    field_entry{"name" , "optional<nbt>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 5> refrain_protocol_v777_wire_wire_lerp_steps_fields{
    field_entry{"position" , "refrain::protocol::v777::wire::wire_vec3", 0, 0, 0},
    field_entry{"movement" , "refrain::protocol::v777::wire::wire_vec3", 0, 0, 0},
    field_entry{"y_rot" , "i8", 0, 0, 0},
    field_entry{"x_rot" , "i8", 0, 0, 0},
    field_entry{"weight" , "f32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_wire_wire_packed_fields{
    field_entry{"entries" , "array<message_signature_packed>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 4> refrain_protocol_v777_wire_wire_body_fields{
    field_entry{"content" , "string", 0, 0, 0},
    field_entry{"time_stamp" , "i64", 0, 0, 0},
    field_entry{"salt" , "i64", 0, 0, 0},
    field_entry{"last_seen" , "refrain::protocol::v777::wire::wire_packed", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_wire_wire_entry_2_fields{
    field_entry{"contents" , "recipe_display_entry", 0, 0, 0},
    field_entry{"flags_" , "i8", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_wire_wire_recipe_display_id_fields{
    field_entry{"index" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_wire_wire_type_settings_fields{
    field_entry{"open" , "bool", 0, 0, 0},
    field_entry{"filtering" , "bool", 0, 0, 0},
};
inline constexpr std::array<field_entry, 4> refrain_protocol_v777_wire_wire_book_settings_fields{
    field_entry{"crafting" , "refrain::protocol::v777::wire::wire_type_settings", 0, 0, 0},
    field_entry{"furnace" , "refrain::protocol::v777::wire::wire_type_settings", 0, 0, 0},
    field_entry{"blast_furnace" , "refrain::protocol::v777::wire::wire_type_settings", 0, 0, 0},
    field_entry{"smoker" , "refrain::protocol::v777::wire::wire_type_settings", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_protocol_v777_wire_wire_network_payload_fields{
    field_entry{"tags" , "map<identifier,array<varint_id>>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_wire_wire_swing_animation_fields{
    field_entry{"type_" , "varint_id", 0, 0, 0},
    field_entry{"duration" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_wire_wire_advancement_holder_fields{
    field_entry{"id" , "identifier", 0, 0, 0},
    field_entry{"value" , "advancement", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_wire_wire_added_fields{
    field_entry{"advancement" , "refrain::protocol::v777::wire::wire_advancement_holder", 0, 0, 0},
    field_entry{"x" , "f32", 0, 0, 0},
    field_entry{"y" , "f32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_protocol_v777_wire_wire_weighted_entry_fields{
    field_entry{"weight" , "varint_id", 0, 0, 0},
    field_entry{"value" , "refrain::protocol::v777::wire::wire_explosion_particle_info", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_wire_wire_position_and_rotation_fields{
    field_entry{"position" , "refrain::protocol::v777::wire::wire_vec3", 0, 0, 0},
    field_entry{"y_rot" , "f32", 0, 0, 0},
    field_entry{"x_rot" , "f32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 4> refrain_protocol_v777_wire_wire_position_move_rotation_fields{
    field_entry{"position" , "refrain::protocol::v777::wire::wire_vec3", 0, 0, 0},
    field_entry{"delta_movement" , "refrain::protocol::v777::wire::wire_vec3", 0, 0, 0},
    field_entry{"y_rot" , "f32", 0, 0, 0},
    field_entry{"x_rot" , "f32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_wire_wire_vec3_fields{
    field_entry{"x" , "f64", 0, 0, 0},
    field_entry{"y" , "f64", 0, 0, 0},
    field_entry{"z" , "f64", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_protocol_v777_wire_wire_vec3i_fields{
    field_entry{"x" , "i32", 0, 0, 0},
    field_entry{"y" , "i32", 0, 0, 0},
    field_entry{"z" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_server_config_log_options_fields{
    field_entry{"level" , "string", 0, 0, 0, std::string_view{"info", 4}},
};
inline constexpr std::array<field_entry, 2> refrain_server_config_host_fields{
    field_entry{"banner" , "string", 0, 0, 0, std::string_view{"auto", 4}},
    field_entry{"logging" , "optional<refrain::server::config::log_options>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_server_config_runtime_fields{
    field_entry{"watchdog_timeout_ms" , "u32", 0, 0, 0, std::string_view{"5000", 4}},
    field_entry{"generation_min_credits" , "u32", 0, 0, 0, std::string_view{"1", 1}, integer_bounds{1, 4294967295}},
    field_entry{"generation_max_credits" , "u32", 0, 0, 0, std::string_view{"8", 1}, integer_bounds{1, 4294967295}},
};
inline constexpr std::array<field_entry, 3> refrain_server_config_world_fields{
    field_entry{"path" , "string", 0, 0, 0, std::string_view{"world", 5}},
    field_entry{"level_name" , "string", 0, 0, 0, std::string_view{"world", 5}},
    field_entry{"allow_nether" , "bool", 0, 0, 0, std::string_view{"true", 4}},
};
inline constexpr std::array<field_entry, 11> refrain_server_config_storage_fields{
    field_entry{"zstd_level" , "i32", 0, 0, 0, std::string_view{"3", 1}, integer_bounds{1, 19}},
    field_entry{"zstd_near_level" , "i32", 0, 0, 0, std::string_view{"1", 1}, integer_bounds{1, 19}},
    field_entry{"zstd_mid_level" , "i32", 0, 0, 0, std::string_view{"3", 1}, integer_bounds{1, 19}},
    field_entry{"zstd_far_level" , "i32", 0, 0, 0, std::string_view{"6", 1}, integer_bounds{1, 19}},
    field_entry{"zstd_near_radius" , "i32", 0, 0, 0, std::string_view{"2", 1}, integer_bounds{0, 2147483647}},
    field_entry{"zstd_mid_radius" , "i32", 0, 0, 0, std::string_view{"8", 1}, integer_bounds{0, 2147483647}},
    field_entry{"autosave_interval_ticks" , "u64", 0, 0, 0, std::string_view{"6000", 4}},
    field_entry{"compact_interval_ticks" , "u64", 0, 0, 0, std::string_view{"0", 1}},
    field_entry{"store_compact_interval_ticks" , "u64", 0, 0, 0, std::string_view{"0", 1}},
    field_entry{"compact_min_bytes" , "u64", 0, 0, 0, std::string_view{"1048576", 7}},
    field_entry{"compact_garbage_percent" , "u32", 0, 0, 0, std::string_view{"40", 2}, integer_bounds{0, 100}},
};
inline constexpr std::array<field_entry, 3> refrain_server_config_status_options_fields{
    field_entry{"enabled" , "bool", 0, 0, 0, std::string_view{"true", 4}},
    field_entry{"motd" , "string", 0, 0, 0, std::string_view{"A Refrain Server", 16}},
    field_entry{"max_players" , "i32", 0, 0, 0, std::string_view{"20", 2}, integer_bounds{0, 1000000}},
};
inline constexpr std::array<field_entry, 4> refrain_server_config_broadcast_options_fields{
    field_entry{"info_bytes_per_tick" , "i64", 0, 0, 0, std::string_view{"1048576", 7}},
    field_entry{"queued_info_bytes" , "i64", 0, 0, 0, std::string_view{"33554432", 8}},
    field_entry{"visibility_pairs_per_tick" , "i64", 0, 0, 0, std::string_view{"100000", 6}},
    field_entry{"spawns_per_tick" , "i64", 0, 0, 0, std::string_view{"8000", 4}},
};
inline constexpr std::array<field_entry, 2> refrain_server_config_stream_options_fields{
    field_entry{"max_connection_backlog" , "i64", 0, 0, 0, std::string_view{"1048576", 7}},
    field_entry{"max_total_backlog" , "i64", 0, 0, 0, std::string_view{"67108864", 8}},
};
inline constexpr std::array<field_entry, 40> refrain_server_config_network_fields{
    field_entry{"bind_host" , "string", 0, 0, 0, std::string_view{"0.0.0.0", 7}},
    field_entry{"port" , "u16", 0, 0, 0, std::string_view{"25565", 5}},
    field_entry{"online_mode" , "bool", 0, 0, 0, std::string_view{"true", 4}},
    field_entry{"prevent_proxy_connections" , "bool", 0, 0, 0, std::string_view{"false", 5}},
    field_entry{"enforce_secure_profile" , "bool", 0, 0, 0, std::string_view{"false", 5}},
    field_entry{"compression_threshold" , "i32", 0, 0, 0, std::string_view{"256", 3}, integer_bounds{-1, 2147483647}},
    field_entry{"view_distance" , "i32", 0, 0, 0, std::string_view{"10", 2}, integer_bounds{2, 32}},
    field_entry{"simulation_distance" , "i32", 0, 0, 0, std::string_view{"10", 2}, integer_bounds{2, 32}},
    field_entry{"entity_tracking_range" , "i32", 0, 0, 0, std::string_view{"512", 3}, integer_bounds{1, 2147483647}},
    field_entry{"transport_instance" , "string", 0, 0, 0, std::string_view{"asio_tcp", 8}},
    field_entry{"protocol_instance" , "optional<string>", 0, 0, 0},
    field_entry{"session_server" , "string", 0, 0, 0, std::string_view{"https://sessionserver.mojang.com", 32}},
    field_entry{"auth_timeout_ms" , "i32", 0, 0, 0, std::string_view{"5000", 4}, integer_bounds{1, 60000}},
    field_entry{"rate_limit" , "i32", 0, 0, 0, std::string_view{"500", 3}, integer_bounds{0, 2147483647}},
    field_entry{"player_idle_timeout" , "i32", 0, 0, 0, std::string_view{"0", 1}, integer_bounds{0, 35791394}},
    field_entry{"teleport_confirmation" , "string", 0, 0, 0, std::string_view{"vanilla", 7}},
    field_entry{"login_timeout_ms" , "i32", 0, 0, 0, std::string_view{"30000", 5}, integer_bounds{1000, 600000}},
    field_entry{"max_connections" , "optional<u32>", 0, 0, 0, std::nullopt, integer_bounds{1, 1000000}},
    field_entry{"pre_play_buffer_bytes" , "u32", 0, 0, 0, std::string_view{"65536", 5}, integer_bounds{1024, 2097154}},
    field_entry{"max_inbound_packets" , "u32", 0, 0, 0, std::string_view{"256", 3}, integer_bounds{1, 1000000}},
    field_entry{"max_inbound_bytes" , "u32", 0, 0, 0, std::string_view{"1048576", 7}, integer_bounds{1, 268435456}},
    field_entry{"max_inbound_packets_total" , "u32", 0, 0, 0, std::string_view{"8192", 4}, integer_bounds{1, 10000000}},
    field_entry{"max_inbound_bytes_total" , "u32", 0, 0, 0, std::string_view{"8388608", 7}, integer_bounds{1, 1073741824}},
    field_entry{"max_connection_tasks" , "u32", 0, 0, 0, std::string_view{"64", 2}, integer_bounds{1, 1000000}},
    field_entry{"max_connection_task_bytes" , "u32", 0, 0, 0, std::string_view{"1048576", 7}, integer_bounds{1, 268435456}},
    field_entry{"connection_task_drain_ms" , "u32", 0, 0, 0, std::string_view{"1000", 4}, integer_bounds{1, 600000}},
    field_entry{"resource_pack_directory" , "string", 0, 0, 0, std::string_view{"", 0}},
    field_entry{"resource_pack_base_url" , "string", 0, 0, 0, std::string_view{"", 0}},
    field_entry{"resource_pack_host" , "string", 0, 0, 0, std::string_view{"", 0}},
    field_entry{"resource_pack_required" , "bool", 0, 0, 0, std::string_view{"false", 5}},
    field_entry{"resource_pack_prompt" , "string", 0, 0, 0, std::string_view{"", 0}},
    field_entry{"resource_pack_description" , "string", 0, 0, 0, std::string_view{"", 0}},
    field_entry{"resource_pack_format" , "i32", 0, 0, 0, std::string_view{"0", 1}, integer_bounds{0, 2147483647}},
    field_entry{"resource_pack_min_format" , "i32", 0, 0, 0, std::string_view{"0", 1}, integer_bounds{0, 2147483647}},
    field_entry{"resource_pack_max_format" , "i32", 0, 0, 0, std::string_view{"0", 1}, integer_bounds{0, 2147483647}},
    field_entry{"resource_pack_max_archive_bytes" , "u64", 0, 0, 0, std::string_view{"0", 1}},
    field_entry{"resource_pack_max_content_bytes" , "u64", 0, 0, 0, std::string_view{"0", 1}},
    field_entry{"status" , "optional<refrain::server::config::status_options>", 0, 0, 0},
    field_entry{"broadcast" , "optional<refrain::server::config::broadcast_options>", 0, 0, 0},
    field_entry{"chunk_stream" , "optional<refrain::server::config::stream_options>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_server_config_permission_defaults_fields{
    field_entry{"default" , "string", 0, 0, 0, std::string_view{"deny", 4}},
    field_entry{"nodes" , "optional<array<string>>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_server_config_operator_rules_fields{
    field_entry{"min_level" , "u8", 0, 0, 0, std::string_view{"1", 1}, integer_bounds{0, 4}},
    field_entry{"nodes" , "optional<array<string>>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_server_config_operator_list_fields{
    field_entry{"players" , "optional<array<string>>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 7> refrain_server_config_permissions_fields{
    field_entry{"defaults" , "optional<refrain::server::config::permission_defaults>", 0, 0, 0},
    field_entry{"op" , "optional<refrain::server::config::operator_rules>", 0, 0, 0},
    field_entry{"ops" , "optional<refrain::server::config::operator_list>", 0, 0, 0},
    field_entry{"grants" , "optional<map<string,array<string>>>", 0, 0, 0},
    field_entry{"groups" , "optional<map<string,array<string>>>", 0, 0, 0},
    field_entry{"contexts" , "optional<map<string,map<string,string>>>", 0, 0, 0},
    field_entry{"context_grants" , "optional<map<string,map<string,array<string>>>>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_server_config_signature_options_fields{
    field_entry{"require" , "bool", 0, 0, 0, std::string_view{"true", 4}},
    field_entry{"policy" , "string", 0, 0, 0, std::string_view{"strict", 6}},
};
inline constexpr std::array<field_entry, 3> refrain_server_config_install_options_fields{
    field_entry{"allow_downgrade" , "bool", 0, 0, 0, std::string_view{"false", 5}},
    field_entry{"replace_same_version" , "bool", 0, 0, 0, std::string_view{"false", 5}},
    field_entry{"keep_signer_pin" , "bool", 0, 0, 0, std::string_view{"false", 5}},
};
inline constexpr std::array<field_entry, 2> refrain_server_config_key_rotation_fields{
    field_entry{"old_key_id" , "string", 0, 0, 0},
    field_entry{"new_key_id" , "string", 0, 0, 0},
};
inline constexpr std::array<field_entry, 4> refrain_server_config_mods_fields{
    field_entry{"signature" , "optional<refrain::server::config::signature_options>", 0, 0, 0},
    field_entry{"install" , "optional<refrain::server::config::install_options>", 0, 0, 0},
    field_entry{"trust" , "optional<map<string,string>>", 0, 0, 0},
    field_entry{"rotation" , "optional<map<string,refrain::server::config::key_rotation>>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_server_config_lifecycle_options_fields{
    field_entry{"hot_install" , "bool", 0, 0, 0, std::string_view{"false", 5}},
    field_entry{"hot_reload" , "bool", 0, 0, 0, std::string_view{"false", 5}},
    field_entry{"hot_reload_data" , "bool", 0, 0, 0, std::string_view{"false", 5}},
};
inline constexpr std::array<field_entry, 1> refrain_server_config_legacy_admin_fields{
    field_entry{"operators" , "optional<array<string>>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_server_config_mods_admin_fields{
    field_entry{"lifecycle" , "optional<refrain::server::config::lifecycle_options>", 0, 0, 0},
    field_entry{"admin" , "optional<refrain::server::config::legacy_admin>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_server_submods_console_config_fields{
    field_entry{"register_command" , "optional<bool>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_server_submods_session_config_fields{
    field_entry{"join_events" , "optional<bool>", 0, 0, 0},
    field_entry{"leave_events" , "optional<bool>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_server_submods_status_config_fields{
    field_entry{"provider_slot" , "optional<bool>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 2> refrain_server_submods_tab_config_fields{
    field_entry{"provider_slot" , "optional<bool>", 0, 0, 0},
    field_entry{"encoder_slot" , "optional<bool>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_server_submods_broadcast_config_fields{
    field_entry{"world_time_interval_ticks" , "optional<u32>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_server_submods_chunks_config_fields{
    field_entry{"tick_interval" , "optional<u32>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 1> refrain_server_submods_commands_config_fields{
    field_entry{"bridge" , "optional<bool>", 0, 0, 0},
};
inline constexpr std::array<enum_value_entry, 3> refrain_services_data_packs_pack_kind_values{
    enum_value_entry{"data" , 0},
    enum_value_entry{"resource" , 1},
    enum_value_entry{"mixed" , 2},
};
inline constexpr std::array<enum_value_entry, 5> refrain_services_data_packs_pack_error_values{
    enum_value_entry{"not_found" , 1},
    enum_value_entry{"invalid_format" , 2},
    enum_value_entry{"version_mismatch" , 3},
    enum_value_entry{"io_error" , 4},
    enum_value_entry{"already_mounted" , 5},
};
inline constexpr std::array<field_entry, 3> refrain_services_data_packs_pack_source_fields{
    field_entry{"path" , "string", 8, 16, 0},
    field_entry{"kind" , "refrain::services::data_packs::pack_kind", 24, 4, 0},
    field_entry{"pack_format" , "u32", 28, 4, 0},
};
inline constexpr std::array<field_entry, 5> refrain_services_data_packs_pack_info_fields{
    field_entry{"pack" , "handle:pack", 8, 8, 0},
    field_entry{"id" , "string", 16, 16, 0},
    field_entry{"version" , "string", 32, 16, 0},
    field_entry{"pack_format" , "u32", 48, 4, 0},
    field_entry{"file_count" , "u64", 56, 8, 0},
};
inline constexpr std::array<enum_value_entry, 3> refrain_services_mod_loader_mod_loader_unload_values{
    enum_value_entry{"clean" , 0},
    enum_value_entry{"retire" , 1},
    enum_value_entry{"restart_required" , 2},
};
inline constexpr std::array<enum_value_entry, 9> refrain_services_mod_loader_mod_loader_error_values{
    enum_value_entry{"invalid_argument" , 1},
    enum_value_entry{"not_found" , 2},
    enum_value_entry{"already_exists" , 3},
    enum_value_entry{"permission_denied" , 4},
    enum_value_entry{"io_error" , 5},
    enum_value_entry{"unsupported" , 6},
    enum_value_entry{"version_mismatch" , 7},
    enum_value_entry{"sandbox_violation" , 8},
    enum_value_entry{"internal" , 9},
};
inline constexpr std::array<enum_value_entry, 4> refrain_services_mod_loader_mod_unload_reason_values{
    enum_value_entry{"shutdown" , 0},
    enum_value_entry{"explicit_request" , 1},
    enum_value_entry{"reload" , 2},
    enum_value_entry{"uninstall" , 3},
};
inline constexpr std::array<field_entry, 6> refrain_services_mod_loader_mod_loader_capabilities_fields{
    field_entry{"loader_id" , "string", 8, 16, 0},
    field_entry{"abi_major" , "u32", 24, 4, 0},
    field_entry{"unload" , "refrain::services::mod_loader::mod_loader_unload", 28, 1, 0},
    field_entry{"sandboxed" , "bool", 29, 1, 0},
    field_entry{"supports_hot_install" , "bool", 30, 1, 0},
    field_entry{"provider" , "string", 32, 16, 0},
};
inline constexpr std::array<field_entry, 10> refrain_services_mod_loader_mod_entry_manifest_fields{
    field_entry{"mod_id" , "string", 8, 16, 0},
    field_entry{"version" , "string", 24, 16, 0},
    field_entry{"abi" , "u32", 40, 4, 0},
    field_entry{"side" , "u32", 44, 4, 0},
    field_entry{"loader" , "string", 48, 16, 0},
    field_entry{"package_root" , "string", 64, 16, 0},
    field_entry{"native_path" , "string", 80, 16, 0},
    field_entry{"wasm_path" , "string", 96, 16, 0},
    field_entry{"symbol" , "string", 112, 16, 0},
    field_entry{"activate_code" , "bool", 128, 1, 0},
};
inline constexpr std::array<field_entry, 1> refrain_services_mod_loader_mod_load_request_fields{
    field_entry{"manifest" , "refrain::services::mod_loader::mod_entry_manifest", 8, 136, 0},
};
inline constexpr std::array<enum_value_entry, 4> refrain_services_net_protocol_protocol_edition_values{
    enum_value_entry{"java" , 0},
    enum_value_entry{"bedrock" , 1},
    enum_value_entry{"refrain" , 2},
    enum_value_entry{"custom" , 3},
};
inline constexpr std::array<enum_value_entry, 5> refrain_services_net_protocol_protocol_error_values{
    enum_value_entry{"frame_too_large" , 1},
    enum_value_entry{"malformed_packet" , 2},
    enum_value_entry{"unknown_packet" , 3},
    enum_value_entry{"unsupported_version" , 4},
    enum_value_entry{"compression_failed" , 5},
};
inline constexpr std::array<enum_value_entry, 4> refrain_services_net_protocol_protocol_event_values{
    enum_value_entry{"status_request" , 0},
    enum_value_entry{"login_request" , 1},
    enum_value_entry{"login_acknowledged" , 2},
    enum_value_entry{"configuration_acknowledged" , 3},
};
inline constexpr std::array<enum_value_entry, 5> refrain_services_net_protocol_connection_state_values{
    enum_value_entry{"handshake" , 0},
    enum_value_entry{"status" , 1},
    enum_value_entry{"login" , 2},
    enum_value_entry{"configuration" , 3},
    enum_value_entry{"play" , 4},
};
inline constexpr std::array<field_entry, 7> refrain_services_net_protocol_protocol_descriptor_fields{
    field_entry{"edition" , "refrain::services::net_protocol::protocol_edition", 4, 4, 0},
    field_entry{"family" , "string", 8, 16, 0},
    field_entry{"canonical_version" , "u32", 24, 4, 0},
    field_entry{"accepted_versions" , "string", 32, 16, 0},
    field_entry{"transport_protocol" , "u32", 48, 4, 0},
    field_entry{"requires_stream" , "bool", 52, 1, 0},
    field_entry{"capabilities" , "string", 56, 16, 0},
};
inline constexpr std::array<field_entry, 1> refrain_services_net_protocol_frame_chunk_fields{
    field_entry{"data" , "bytes", 8, 16, 0},
};
inline constexpr std::array<field_entry, 2> refrain_services_net_protocol_decoded_packet_fields{
    field_entry{"header" , "refrain::services::net_protocol::frame_header", 4, 12, 0},
    field_entry{"packet" , "refrain::services::net_protocol::packet_view", 16, 24, 0},
};
inline constexpr std::array<field_entry, 2> refrain_services_net_protocol_protocol_version_fields{
    field_entry{"protocol" , "u32", 4, 4, 0},
    field_entry{"name" , "string", 8, 16, 0},
};
inline constexpr std::array<field_entry, 2> refrain_services_net_protocol_frame_header_fields{
    field_entry{"length" , "u32", 4, 4, 0},
    field_entry{"uncompressed_length" , "u32", 8, 4, 0},
};
inline constexpr std::array<field_entry, 2> refrain_services_net_protocol_packet_view_fields{
    field_entry{"packet_id" , "u32", 4, 4, 0},
    field_entry{"payload" , "bytes", 8, 16, 0},
};
inline constexpr std::array<field_entry, 1> refrain_services_net_protocol_encoded_packet_fields{
    field_entry{"data" , "bytes", 8, 16, 0},
};
inline constexpr std::array<field_entry, 1> refrain_services_net_protocol_connection_ref_fields{
    field_entry{"connection" , "u64", 8, 8, 0},
};
inline constexpr std::array<enum_value_entry, 7> refrain_services_net_session_session_error_values{
    enum_value_entry{"invalid_argument" , 1},
    enum_value_entry{"not_joined" , 2},
    enum_value_entry{"unavailable" , 3},
    enum_value_entry{"malformed_profile" , 4},
    enum_value_entry{"not_found" , 5},
    enum_value_entry{"already_open" , 6},
    enum_value_entry{"unsupported" , 7},
};
inline constexpr std::array<field_entry, 3> refrain_services_net_session_session_profile_fields{
    field_entry{"id" , "string", 8, 16, 0},
    field_entry{"name" , "string", 24, 16, 0},
    field_entry{"properties" , "bytes", 40, 16, 0},
};
inline constexpr std::array<field_entry, 7> refrain_services_net_session_menu_click_result_fields{
    field_entry{"slot" , "i32", 4, 4, 0},
    field_entry{"button" , "i32", 8, 4, 0},
    field_entry{"accepted" , "bool", 12, 1, 0},
    field_entry{"slot_count" , "u32", 16, 4, 0},
    field_entry{"slot_item" , "string", 24, 16, 0},
    field_entry{"carried_count" , "u32", 40, 4, 0},
    field_entry{"carried_item" , "string", 48, 16, 0},
};
inline constexpr std::array<enum_value_entry, 3> refrain_services_net_translator_translation_error_values{
    enum_value_entry{"unsupported" , 1},
    enum_value_entry{"malformed_packet" , 2},
    enum_value_entry{"internal" , 3},
};
inline constexpr std::array<field_entry, 4> refrain_services_net_translator_translator_descriptor_fields{
    field_entry{"name" , "string", 8, 16, 0},
    field_entry{"source_family" , "string", 24, 16, 0},
    field_entry{"target_family" , "string", 40, 16, 0},
    field_entry{"capabilities" , "string", 56, 16, 0},
};
inline constexpr std::array<field_entry, 5> refrain_services_net_translator_translation_request_fields{
    field_entry{"connection" , "u64", 8, 8, 0},
    field_entry{"source_protocol" , "u32", 16, 4, 0},
    field_entry{"target_protocol" , "u32", 20, 4, 0},
    field_entry{"packet_id" , "u32", 24, 4, 0},
    field_entry{"payload" , "bytes", 32, 16, 0},
};
inline constexpr std::array<field_entry, 2> refrain_services_net_translator_translation_result_fields{
    field_entry{"packet_id" , "u32", 4, 4, 0},
    field_entry{"payload" , "bytes", 8, 16, 0},
};
inline constexpr std::array<enum_value_entry, 4> refrain_services_permissions_subject_kind_values{
    enum_value_entry{"console" , 0},
    enum_value_entry{"player" , 1},
    enum_value_entry{"entity" , 2},
    enum_value_entry{"plugin" , 3},
};
inline constexpr std::array<field_entry, 2> refrain_services_permissions_permission_context_entry_fields{
    field_entry{"key" , "string", 8, 16, 0},
    field_entry{"value" , "string", 24, 16, 0},
};
inline constexpr std::array<field_entry, 3> refrain_services_permissions_permission_context_fields{
    field_entry{"world" , "string", 8, 16, 0},
    field_entry{"gamemode" , "string", 24, 16, 0},
    field_entry{"extra" , "slice<refrain::services::permissions::permission_context_entry>", 40, 16, 0},
};
inline constexpr std::array<field_entry, 3> refrain_services_permissions_subject_ref_fields{
    field_entry{"kind" , "refrain::services::permissions::subject_kind", 4, 4, 0},
    field_entry{"id" , "string", 8, 16, 0},
    field_entry{"profile_name" , "string", 24, 16, 0},
};
inline constexpr std::array<enum_value_entry, 3> refrain_services_permissions_permission_result_values{
    enum_value_entry{"allowed" , 0},
    enum_value_entry{"denied" , 1},
    enum_value_entry{"not_handled" , 2},
};
inline constexpr std::array<field_entry, 4> refrain_services_permissions_permission_query_fields{
    field_entry{"subject" , "refrain::services::permissions::subject_ref", 8, 40, 0},
    field_entry{"node" , "string", 48, 16, 0},
    field_entry{"context" , "refrain::services::permissions::permission_context", 64, 56, 0},
    field_entry{"op_level" , "u32", 120, 4, 0},
};
inline constexpr std::array<enum_value_entry, 4> refrain_services_permissions_permission_error_values{
    enum_value_entry{"invalid_argument" , 1},
    enum_value_entry{"parse_error" , 2},
    enum_value_entry{"not_initialized" , 3},
    enum_value_entry{"unavailable" , 4},
};
inline constexpr std::array<enum_value_entry, 3> refrain_services_runtime_runtime_error_values{
    enum_value_entry{"invalid_config" , 1},
    enum_value_entry{"io_error" , 2},
    enum_value_entry{"internal" , 3},
};
inline constexpr std::array<field_entry, 23> refrain_services_runtime_runtime_config_fields{
    field_entry{"world_path" , "string", 8, 16, 0},
    field_entry{"ticks" , "i64", 24, 8, 0},
    field_entry{"command_file" , "string", 32, 16, 0},
    field_entry{"script_file" , "string", 48, 16, 0},
    field_entry{"hash_every" , "u64", 64, 8, 0},
    field_entry{"world_zstd_level" , "i32", 72, 4, 0},
    field_entry{"zstd_near_level" , "i32", 76, 4, 0},
    field_entry{"zstd_mid_level" , "i32", 80, 4, 0},
    field_entry{"zstd_far_level" , "i32", 84, 4, 0},
    field_entry{"zstd_near_radius" , "i32", 88, 4, 0},
    field_entry{"zstd_mid_radius" , "i32", 92, 4, 0},
    field_entry{"watchdog_timeout_ms" , "u32", 96, 4, 0},
    field_entry{"autosave_interval_ticks" , "u64", 104, 8, 0},
    field_entry{"compact_interval_ticks" , "u64", 112, 8, 0},
    field_entry{"compact_min_bytes" , "u64", 120, 8, 0},
    field_entry{"compact_garbage_percent" , "u32", 128, 4, 0},
    field_entry{"store_compact_interval_ticks" , "u64", 136, 8, 0},
    field_entry{"content_store" , "string", 144, 16, 0},
    field_entry{"content_gc_apply" , "bool", 160, 1, 0},
    field_entry{"content_gc_keep_days" , "i32", 164, 4, 0},
    field_entry{"content_gc_budget_ms" , "u64", 168, 8, 0},
    field_entry{"content_gc_interval_ticks" , "u64", 176, 8, 0},
    field_entry{"config_dir" , "string", 184, 16, 0},
};
inline constexpr std::array<enum_value_entry, 9> refrain_services_script_host_script_error_values{
    enum_value_entry{"invalid_argument" , 1},
    enum_value_entry{"not_found" , 2},
    enum_value_entry{"permission_denied" , 3},
    enum_value_entry{"unsupported" , 4},
    enum_value_entry{"budget_exceeded" , 5},
    enum_value_entry{"deadline_exceeded" , 6},
    enum_value_entry{"guest_trapped" , 7},
    enum_value_entry{"quarantined" , 8},
    enum_value_entry{"internal" , 9},
};
inline constexpr std::array<field_entry, 3> refrain_services_script_host_script_call_request_fields{
    field_entry{"callback" , "string", 8, 16, 0},
    field_entry{"arguments" , "bytes", 24, 16, 0},
    field_entry{"loader" , "string", 40, 16, 0},
};
inline constexpr std::array<field_entry, 1> refrain_services_script_host_script_call_result_fields{
    field_entry{"value" , "i32", 4, 4, 0},
};
inline constexpr std::array<field_entry, 3> refrain_services_session_lifecycle_player_info_fields{
    field_entry{"connection" , "u64", 8, 8, 0},
    field_entry{"name" , "string", 16, 16, 0},
    field_entry{"world" , "string", 32, 16, 0},
};
inline constexpr std::array<field_entry, 4> refrain_services_session_status_status_request_fields{
    field_entry{"protocol" , "u32", 4, 4, 0},
    field_entry{"host" , "string", 8, 16, 0},
    field_entry{"port" , "u16", 24, 2, 0},
    field_entry{"online_players" , "u32", 28, 4, 0},
};
inline constexpr std::array<field_entry, 3> refrain_services_session_status_status_view_fields{
    field_entry{"description" , "string", 8, 16, 0},
    field_entry{"online_players" , "u32", 24, 4, 0},
    field_entry{"max_players" , "u32", 28, 4, 0},
};
inline constexpr std::array<field_entry, 2> refrain_services_session_tab_tab_request_fields{
    field_entry{"connection" , "u64", 8, 8, 0},
    field_entry{"player_name" , "string", 16, 16, 0},
};
inline constexpr std::array<field_entry, 2> refrain_services_session_tab_tab_view_fields{
    field_entry{"header" , "string", 8, 16, 0},
    field_entry{"footer" , "string", 24, 16, 0},
};
inline constexpr std::array<enum_value_entry, 8> refrain_services_sim_sim_error_values{
    enum_value_entry{"invalid_handle" , 1},
    enum_value_entry{"already_open" , 2},
    enum_value_entry{"not_found" , 3},
    enum_value_entry{"io_error" , 4},
    enum_value_entry{"internal" , 5},
    enum_value_entry{"out_of_bounds" , 6},
    enum_value_entry{"invalid_argument" , 7},
    enum_value_entry{"storage_unavailable" , 8},
};
inline constexpr std::array<field_entry, 2> refrain_services_sim_sim_config_fields{
    field_entry{"storage" , "refrain::services::storage::storage_handle", 8, 56, 0},
    field_entry{"seed" , "i64", 64, 8, 0},
};
inline constexpr std::array<field_entry, 1> refrain_services_sim_sim_capabilities_fields{
    field_entry{"in_process_aggregate" , "bool", 4, 1, 0},
};
inline constexpr std::array<field_entry, 2> refrain_services_sim_sim_aggregate_fields{
    field_entry{"aggregate" , "opaque_ptr", 8, 8, 0},
    field_entry{"layout" , "u32", 16, 4, 0},
};
inline constexpr std::array<field_entry, 24> refrain_services_sim_player_info_fields{
    field_entry{"connection" , "u64", 8, 8, 0},
    field_entry{"profile_id" , "bytes", 16, 16, 0},
    field_entry{"name" , "string", 32, 16, 0},
    field_entry{"world" , "string", 48, 16, 0},
    field_entry{"entity_id" , "u64", 64, 8, 0},
    field_entry{"x" , "f64", 72, 8, 0},
    field_entry{"y" , "f64", 80, 8, 0},
    field_entry{"z" , "f64", 88, 8, 0},
    field_entry{"yaw" , "f32", 96, 4, 0},
    field_entry{"pitch" , "f32", 100, 4, 0},
    field_entry{"on_ground" , "bool", 104, 1, 0},
    field_entry{"game_mode" , "u32", 108, 4, 0},
    field_entry{"health" , "f32", 112, 4, 0},
    field_entry{"view_distance" , "i32", 116, 4, 0},
    field_entry{"client_driven" , "bool", 120, 1, 0},
    field_entry{"dead" , "bool", 121, 1, 0},
    field_entry{"food_level" , "i32", 124, 4, 0},
    field_entry{"saturation" , "f32", 128, 4, 0},
    field_entry{"experience_progress" , "f32", 132, 4, 0},
    field_entry{"experience_level" , "i32", 136, 4, 0},
    field_entry{"total_experience" , "i32", 140, 4, 0},
    field_entry{"last_attacker" , "u64", 144, 8, 0},
    field_entry{"last_damage" , "u32", 152, 4, 0},
    field_entry{"selected_slot" , "u8", 156, 1, 0},
};
inline constexpr std::array<field_entry, 10> refrain_services_sim_player_registration_fields{
    field_entry{"connection" , "u64", 8, 8, 0},
    field_entry{"profile_id" , "bytes", 16, 16, 0},
    field_entry{"name" , "string", 32, 16, 0},
    field_entry{"world" , "string", 48, 16, 0},
    field_entry{"x" , "f64", 64, 8, 0},
    field_entry{"y" , "f64", 72, 8, 0},
    field_entry{"z" , "f64", 80, 8, 0},
    field_entry{"game_mode" , "u32", 88, 4, 0},
    field_entry{"inventory_slots" , "u32", 92, 4, 0},
    field_entry{"client_driven" , "bool", 96, 1, 0},
};
inline constexpr std::array<field_entry, 3> refrain_services_sim_item_rule_fields{
    field_entry{"name" , "string", 8, 16, 0},
    field_entry{"max_stack_size" , "u16", 24, 2, 0},
    field_entry{"max_damage" , "u32", 28, 4, 0},
};
inline constexpr std::array<field_entry, 7> refrain_services_sim_player_move_result_fields{
    field_entry{"corrected" , "bool", 4, 1, 0},
    field_entry{"x" , "f64", 8, 8, 0},
    field_entry{"y" , "f64", 16, 8, 0},
    field_entry{"z" , "f64", 24, 8, 0},
    field_entry{"yaw" , "f32", 32, 4, 0},
    field_entry{"pitch" , "f32", 36, 4, 0},
    field_entry{"view_distance" , "i32", 40, 4, 0},
};
inline constexpr std::array<field_entry, 5> refrain_services_sim_entity_info_fields{
    field_entry{"id" , "u64", 8, 8, 0},
    field_entry{"type" , "string", 16, 16, 0},
    field_entry{"x" , "f64", 32, 8, 0},
    field_entry{"y" , "f64", 40, 8, 0},
    field_entry{"z" , "f64", 48, 8, 0},
};
inline constexpr std::array<field_entry, 2> refrain_services_sim_light_section_change_fields{
    field_entry{"pos" , "refrain::core::chunk_pos", 4, 12, 0},
    field_entry{"section_y" , "i8", 16, 1, 0},
};
inline constexpr std::array<field_entry, 1> refrain_services_sim_block_edit_batch_fields{
    field_entry{"entries" , "slice<refrain::core::block_change>", 8, 16, 0},
};
inline constexpr std::array<field_entry, 1> refrain_services_sim_light_change_batch_fields{
    field_entry{"entries" , "slice<refrain::services::sim::light_section_change>", 8, 16, 0},
};
inline constexpr std::array<enum_value_entry, 3> refrain_services_sim_damage_result_values{
    enum_value_entry{"unchanged" , 0},
    enum_value_entry{"damaged" , 1},
    enum_value_entry{"broken" , 2},
};
inline constexpr std::array<field_entry, 2> refrain_services_sim_inventory_enchantment_fields{
    field_entry{"name" , "string", 8, 16, 0},
    field_entry{"level" , "u32", 24, 4, 0},
};
inline constexpr std::array<field_entry, 5> refrain_services_sim_inventory_item_fields{
    field_entry{"item" , "string", 8, 16, 0},
    field_entry{"count" , "u32", 24, 4, 0},
    field_entry{"damage" , "u32", 28, 4, 0},
    field_entry{"custom_name" , "string", 32, 16, 0},
    field_entry{"enchantments" , "slice<refrain::services::sim::inventory_enchantment>", 48, 16, 0},
};
inline constexpr std::array<enum_value_entry, 7> refrain_services_storage_storage_error_values{
    enum_value_entry{"open_failed" , 1},
    enum_value_entry{"not_found" , 2},
    enum_value_entry{"corrupt_data" , 3},
    enum_value_entry{"io_error" , 4},
    enum_value_entry{"version_mismatch" , 5},
    enum_value_entry{"read_only" , 6},
    enum_value_entry{"already_open" , 7},
};
inline constexpr std::array<field_entry, 3> refrain_services_storage_world_open_config_fields{
    field_entry{"world_path" , "string", 8, 16, 0},
    field_entry{"gamepack_id" , "string", 24, 16, 0},
    field_entry{"flags" , "u32", 40, 4, 0},
};
inline constexpr std::array<field_entry, 3> refrain_services_storage_storage_handle_fields{
    field_entry{"world" , "handle:storage_world", 8, 8, 0},
    field_entry{"owner" , "refrain::host::core::provider_ref", 16, 32, 0},
    field_entry{"store_token" , "u64", 48, 8, 0},
};
inline constexpr std::array<field_entry, 2> refrain_services_storage_chunk_key_fields{
    field_entry{"pos" , "refrain::core::chunk_pos", 4, 12, 0},
    field_entry{"format_version" , "u32", 16, 4, 0},
};
inline constexpr std::array<field_entry, 3> refrain_services_storage_chunk_read_result_fields{
    field_entry{"bytes_read" , "u32", 4, 4, 0},
    field_entry{"format_version" , "u32", 8, 4, 0},
    field_entry{"record_version" , "u64", 16, 8, 0},
};
inline constexpr std::array<field_entry, 2> refrain_services_storage_in_process_store_fields{
    field_entry{"store" , "opaque_ptr", 8, 8, 0},
    field_entry{"layout" , "u32", 16, 4, 0},
};
inline constexpr std::array<field_entry, 1> refrain_services_storage_storage_capabilities_fields{
    field_entry{"in_process_store" , "bool", 4, 1, 0},
};
inline constexpr std::array<enum_value_entry, 8> refrain_services_transport_transport_error_values{
    enum_value_entry{"invalid_argument" , 1},
    enum_value_entry{"not_found" , 2},
    enum_value_entry{"already_exists" , 3},
    enum_value_entry{"permission_denied" , 4},
    enum_value_entry{"io_error" , 5},
    enum_value_entry{"out_of_memory" , 6},
    enum_value_entry{"unsupported" , 7},
    enum_value_entry{"closed" , 8},
};
inline constexpr std::array<enum_value_entry, 7> refrain_services_transport_transport_protocol_values{
    enum_value_entry{"tcp" , 0},
    enum_value_entry{"tls_tcp" , 1},
    enum_value_entry{"raknet" , 2},
    enum_value_entry{"unix_stream" , 3},
    enum_value_entry{"memory_stream" , 4},
    enum_value_entry{"memory_message" , 5},
    enum_value_entry{"custom" , 6},
};
inline constexpr std::array<enum_value_entry, 4> refrain_services_transport_transport_event_kind_values{
    enum_value_entry{"opened" , 1},
    enum_value_entry{"data" , 2},
    enum_value_entry{"closed" , 3},
    enum_value_entry{"error" , 4},
};
inline constexpr std::array<field_entry, 2> refrain_services_transport_transport_endpoint_fields{
    field_entry{"host" , "string", 8, 16, 0},
    field_entry{"port" , "u16", 24, 2, 0},
};
inline constexpr std::array<field_entry, 7> refrain_services_transport_transport_descriptor_fields{
    field_entry{"provider" , "string", 8, 16, 0},
    field_entry{"protocol" , "refrain::services::transport::transport_protocol", 24, 4, 0},
    field_entry{"reliable" , "bool", 28, 1, 0},
    field_entry{"ordered" , "bool", 29, 1, 0},
    field_entry{"message_oriented" , "bool", 30, 1, 0},
    field_entry{"mtu" , "u32", 32, 4, 0},
    field_entry{"backpressure" , "bool", 36, 1, 0},
};
inline constexpr std::array<field_entry, 4> refrain_services_transport_transport_event_fields{
    field_entry{"kind" , "refrain::services::transport::transport_event_kind", 4, 4, 0},
    field_entry{"connection" , "u64", 8, 8, 0},
    field_entry{"data" , "bytes", 16, 16, 0},
    field_entry{"error" , "string", 32, 16, 0},
};
inline constexpr std::array<enum_value_entry, 8> refrain_services_world_world_error_values{
    enum_value_entry{"chunk_not_loaded" , 1},
    enum_value_entry{"out_of_bounds" , 2},
    enum_value_entry{"not_implemented" , 3},
    enum_value_entry{"internal" , 4},
    enum_value_entry{"already_open" , 5},
    enum_value_entry{"open_failed" , 6},
    enum_value_entry{"storage_unavailable" , 7},
    enum_value_entry{"already_exists" , 8},
};
inline constexpr std::array<field_entry, 3> refrain_services_world_world_config_fields{
    field_entry{"storage" , "refrain::services::storage::storage_handle", 8, 56, 0},
    field_entry{"seed" , "i64", 64, 8, 0},
    field_entry{"aggregate" , "refrain::services::sim::sim_aggregate", 72, 24, 0},
};
inline constexpr std::array<field_entry, 1> refrain_services_world_world_capabilities_fields{
    field_entry{"in_process_world" , "bool", 4, 1, 0},
};
inline constexpr std::array<field_entry, 11> refrain_services_world_level_info_fields{
    field_entry{"data_version" , "i32", 4, 4, 0},
    field_entry{"seed" , "i64", 8, 8, 0},
    field_entry{"spawn_x" , "i32", 16, 4, 0},
    field_entry{"spawn_y" , "i32", 20, 4, 0},
    field_entry{"spawn_z" , "i32", 24, 4, 0},
    field_entry{"time" , "i64", 32, 8, 0},
    field_entry{"level_name" , "string", 40, 16, 0},
    field_entry{"game_mode" , "i32", 56, 4, 0},
    field_entry{"hardcore" , "bool", 60, 1, 0},
    field_entry{"difficulty" , "i32", 64, 4, 0},
    field_entry{"difficulty_locked" , "bool", 68, 1, 0},
};
inline constexpr std::array<field_entry, 2> refrain_services_world_level_projection_fields{
    field_entry{"level" , "refrain::services::world::level_info", 8, 72, 0},
    field_entry{"has_chunks" , "bool", 80, 1, 0},
};
inline constexpr std::array<field_entry, 5> refrain_services_world_zstd_policy_fields{
    field_entry{"near_level" , "i32", 4, 4, 0},
    field_entry{"mid_level" , "i32", 8, 4, 0},
    field_entry{"far_level" , "i32", 12, 4, 0},
    field_entry{"near_radius" , "i32", 16, 4, 0},
    field_entry{"mid_radius" , "i32", 20, 4, 0},
};
inline constexpr std::array<enum_value_entry, 4> refrain_services_world_ticket_kind_values{
    enum_value_entry{"player" , 0},
    enum_value_entry{"spawn" , 1},
    enum_value_entry{"forced" , 2},
    enum_value_entry{"portal" , 3},
};
inline constexpr std::array<field_entry, 2> refrain_services_world_spawn_check_fields{
    field_entry{"stored" , "bool", 4, 1, 0},
    field_entry{"free" , "bool", 5, 1, 0},
};
inline constexpr std::array<field_entry, 4> refrain_services_world_surface_spawn_fields{
    field_entry{"found" , "bool", 4, 1, 0},
    field_entry{"x" , "i32", 8, 4, 0},
    field_entry{"y" , "i32", 12, 4, 0},
    field_entry{"z" , "i32", 16, 4, 0},
};
inline constexpr std::array<field_entry, 2> refrain_services_world_resident_column_fields{
    field_entry{"pos" , "refrain::core::chunk_pos", 4, 12, 0},
    field_entry{"dirty" , "bool", 16, 1, 0},
};
inline constexpr std::array<field_entry, 4> refrain_services_world_chunk_payload_fields{
    field_entry{"pos" , "refrain::core::chunk_pos", 4, 12, 0},
    field_entry{"revision" , "u64", 16, 8, 0},
    field_entry{"dirty" , "bool", 24, 1, 0},
    field_entry{"payload" , "bytes", 32, 16, 0},
};
inline constexpr std::array<field_entry, 4> refrain_services_world_snapshot_payload_fields{
    field_entry{"pos" , "refrain::core::chunk_pos", 4, 12, 0},
    field_entry{"revision" , "u64", 16, 8, 0},
    field_entry{"zstd_level" , "i32", 24, 4, 0},
    field_entry{"payload" , "bytes", 32, 16, 0},
};
inline constexpr std::array<field_entry, 1> refrain_services_world_snapshot_batch_fields{
    field_entry{"entries" , "slice<refrain::services::world::snapshot_payload>", 8, 16, 0},
};
inline constexpr std::array<field_entry, 4> refrain_services_world_snapshot_capture_entry_fields{
    field_entry{"pos" , "refrain::core::chunk_pos", 4, 12, 0},
    field_entry{"revision" , "u64", 16, 8, 0},
    field_entry{"zstd_level" , "i32", 24, 4, 0},
    field_entry{"token" , "u64", 32, 8, 0},
};
inline constexpr std::array<field_entry, 1> refrain_services_world_snapshot_capture_batch_fields{
    field_entry{"entries" , "slice<refrain::services::world::snapshot_capture_entry>", 8, 16, 0},
};
inline constexpr std::array<field_entry, 1> refrain_services_world_snapshot_encoded_fields{
    field_entry{"payload" , "bytes", 8, 16, 0},
};
inline constexpr std::array<field_entry, 2> refrain_services_world_snapshot_ack_fields{
    field_entry{"pos" , "refrain::core::chunk_pos", 4, 12, 0},
    field_entry{"revision" , "u64", 16, 8, 0},
};
inline constexpr std::array<field_entry, 4> refrain_services_world_gameplay_settings_fields{
    field_entry{"game_mode" , "i32", 4, 4, 0},
    field_entry{"hardcore" , "bool", 8, 1, 0},
    field_entry{"difficulty" , "i32", 12, 4, 0},
    field_entry{"difficulty_locked" , "bool", 16, 1, 0},
};
inline constexpr std::array<field_entry, 12> refrain_services_world_clock_state_fields{
    field_entry{"game_time" , "i64", 8, 8, 0},
    field_entry{"total_ticks" , "i64", 16, 8, 0},
    field_entry{"partial_tick" , "f32", 24, 4, 0},
    field_entry{"rate" , "f32", 28, 4, 0},
    field_entry{"paused" , "bool", 32, 1, 0},
    field_entry{"raining" , "bool", 33, 1, 0},
    field_entry{"thundering" , "bool", 34, 1, 0},
    field_entry{"rain_time" , "i32", 36, 4, 0},
    field_entry{"thunder_time" , "i32", 40, 4, 0},
    field_entry{"clear_weather_time" , "i32", 44, 4, 0},
    field_entry{"rain_level" , "f32", 48, 4, 0},
    field_entry{"thunder_level" , "f32", 52, 4, 0},
};
inline constexpr std::array<field_entry, 3> refrain_services_world_item_rule_fields{
    field_entry{"name" , "string", 8, 16, 0},
    field_entry{"max_stack_size" , "u16", 24, 2, 0},
    field_entry{"max_damage" , "u32", 28, 4, 0},
};
inline constexpr std::array<field_entry, 4> refrain_services_world_object_store_stats_fields{
    field_entry{"objects" , "u64", 8, 8, 0},
    field_entry{"segments" , "u64", 16, 8, 0},
    field_entry{"live_bytes" , "u64", 24, 8, 0},
    field_entry{"garbage_bytes" , "u64", 32, 8, 0},
};
inline constexpr std::array<field_entry, 3> refrain_services_world_world_compact_fields{
    field_entry{"objects" , "refrain::services::world::object_store_stats", 8, 40, 0},
    field_entry{"blobs" , "refrain::services::world::object_store_stats", 48, 40, 0},
    field_entry{"repaired" , "bool", 88, 1, 0},
};
inline constexpr std::array<field_entry, 7> refrain_services_world_palette_maintenance_report_fields{
    field_entry{"entries_before" , "u64", 8, 8, 0},
    field_entry{"entries_after" , "u64", 16, 8, 0},
    field_entry{"chunks" , "u64", 24, 8, 0},
    field_entry{"regions" , "u64", 32, 8, 0},
    field_entry{"bytes_before" , "u64", 40, 8, 0},
    field_entry{"bytes_after" , "u64", 48, 8, 0},
    field_entry{"recovered" , "bool", 56, 1, 0},
};
inline constexpr std::array<enum_value_entry, 5> refrain_services_world_migration_world_migration_error_values{
    enum_value_entry{"unsupported_version" , 1},
    enum_value_entry{"invalid_request" , 2},
    enum_value_entry{"io_error" , 3},
    enum_value_entry{"corrupt_world" , 4},
    enum_value_entry{"migration_failed" , 5},
};
inline constexpr std::array<field_entry, 2> refrain_services_world_migration_world_migration_capabilities_fields{
    field_entry{"min_version" , "i32", 4, 4, 0},
    field_entry{"target_version" , "i32", 8, 4, 0},
};
inline constexpr std::array<field_entry, 3> refrain_services_world_migration_world_migration_plan_fields{
    field_entry{"from_version" , "i32", 4, 4, 0},
    field_entry{"to_version" , "i32", 8, 4, 0},
    field_entry{"steps" , "u32", 12, 4, 0},
};
inline constexpr std::array<field_entry, 4> refrain_services_world_migration_world_migration_request_fields{
    field_entry{"world_path" , "string", 8, 16, 0},
    field_entry{"from_version" , "i32", 24, 4, 0},
    field_entry{"to_version" , "i32", 28, 4, 0},
    field_entry{"dry_run" , "bool", 32, 1, 0},
};
inline constexpr std::array<field_entry, 9> refrain_services_world_migration_world_migration_report_fields{
    field_entry{"from_version" , "i32", 4, 4, 0},
    field_entry{"to_version" , "i32", 8, 4, 0},
    field_entry{"steps" , "u32", 12, 4, 0},
    field_entry{"chunks_scanned" , "u64", 16, 8, 0},
    field_entry{"chunks_migrated" , "u64", 24, 8, 0},
    field_entry{"player_records_scanned" , "u64", 32, 8, 0},
    field_entry{"player_records_migrated" , "u64", 40, 8, 0},
    field_entry{"no_op" , "bool", 48, 1, 0},
    field_entry{"dry_run" , "bool", 49, 1, 0},
};
inline constexpr std::array<enum_value_entry, 4> refrain_services_worldgen_worldgen_error_values{
    enum_value_entry{"invalid_config" , 1},
    enum_value_entry{"cancelled" , 2},
    enum_value_entry{"provider_unavailable" , 3},
    enum_value_entry{"internal" , 4},
};
inline constexpr std::array<enum_value_entry, 6> refrain_services_worldgen_gen_stage_values{
    enum_value_entry{"empty" , 0},
    enum_value_entry{"biomes" , 1},
    enum_value_entry{"noise" , 2},
    enum_value_entry{"surface" , 3},
    enum_value_entry{"features" , 4},
    enum_value_entry{"full" , 5},
};
inline constexpr std::array<field_entry, 4> refrain_services_worldgen_worldgen_config_fields{
    field_entry{"seed" , "u64", 8, 8, 0},
    field_entry{"view_distance" , "i32", 16, 4, 0},
    field_entry{"flags" , "u32", 20, 4, 0},
    field_entry{"preset" , "string", 24, 16, 0},
};
inline constexpr std::array<field_entry, 3> refrain_services_worldgen_generate_outcome_fields{
    field_entry{"stage" , "refrain::services::worldgen::gen_stage", 4, 4, 0},
    field_entry{"generated_blocks" , "u32", 8, 4, 0},
    field_entry{"elapsed_us" , "u64", 16, 8, 0},
};
inline constexpr std::array<enum_value_entry, 10> refrain_storage_chunk_status_values{
    enum_value_entry{"empty" , 0},
    enum_value_entry{"structure_starts" , 1},
    enum_value_entry{"structure_references" , 2},
    enum_value_entry{"biomes" , 3},
    enum_value_entry{"terrain" , 4},
    enum_value_entry{"features" , 5},
    enum_value_entry{"initialize_light" , 6},
    enum_value_entry{"light" , 7},
    enum_value_entry{"spawn" , 8},
    enum_value_entry{"full" , 9},
};
inline constexpr std::array<enum_value_entry, 2> refrain_storage_section_kind_values{
    enum_value_entry{"single_value" , 0},
    enum_value_entry{"palette" , 1},
};
inline constexpr std::array<field_entry, 3> refrain_storage_block_pos_fields{
    field_entry{"x" , "i32", 0, 0, 0},
    field_entry{"y" , "i16", 0, 0, 0},
    field_entry{"z" , "i32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_storage_palette_entry_fields{
    field_entry{"key" , "string", 0, 0, 0},
    field_entry{"count" , "u16", 0, 0, 0},
    field_entry{"state" , "u32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 10> refrain_storage_section_record_fields{
    field_entry{"y" , "i8", 0, 0, 0},
    field_entry{"block_count" , "u16", 0, 0, 0},
    field_entry{"kind" , "refrain::storage::section_kind", 0, 0, 0},
    field_entry{"bits_per_entry" , "u8", 0, 0, 0},
    field_entry{"palette" , "array<refrain::storage::palette_entry>", 0, 0, 0},
    field_entry{"data" , "array<u64>", 0, 0, 0},
    field_entry{"biome_kind" , "refrain::storage::section_kind", 0, 0, 0},
    field_entry{"biome_bits_per_entry" , "u8", 0, 0, 0},
    field_entry{"biome_palette" , "array<string>", 0, 0, 0},
    field_entry{"biome_data" , "array<u64>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_storage_light_section_fields{
    field_entry{"y" , "i8", 0, 0, 0},
    field_entry{"block_light" , "bytes", 0, 0, 0},
    field_entry{"sky_light" , "bytes", 0, 0, 0},
};
inline constexpr std::array<field_entry, 3> refrain_storage_heightmap_record_fields{
    field_entry{"name" , "string", 0, 0, 0},
    field_entry{"bits_per_entry" , "u8", 0, 0, 0},
    field_entry{"data" , "array<u64>", 0, 0, 0},
};
inline constexpr std::array<field_entry, 5> refrain_storage_saved_tick_fields{
    field_entry{"id" , "string", 0, 0, 0},
    field_entry{"pos" , "refrain::storage::block_pos", 0, 0, 0},
    field_entry{"priority" , "i8", 0, 0, 0},
    field_entry{"kind" , "u8", 0, 0, 0},
    field_entry{"remaining_ticks" , "u32", 0, 0, 0},
};
inline constexpr std::array<field_entry, 8> refrain_storage_entity_record_fields{
    field_entry{"id" , "string", 0, 0, 0},
    field_entry{"x" , "f64", 0, 0, 0},
    field_entry{"y" , "f64", 0, 0, 0},
    field_entry{"z" , "f64", 0, 0, 0},
    field_entry{"yaw" , "f32", 0, 0, 0},
    field_entry{"pitch" , "f32", 0, 0, 0},
    field_entry{"pos" , "refrain::storage::block_pos", 0, 0, 0},
    field_entry{"data" , "bytes", 0, 0, 0},
};
inline constexpr std::array<field_entry, 19> refrain_storage_chunk_fields{
    field_entry{"format_version" , "u16", 0, 0, 0, std::string_view{"1", 1}},
    field_entry{"status" , "refrain::storage::chunk_status", 0, 0, 0},
    field_entry{"last_update" , "i64", 0, 0, 0},
    field_entry{"inhabited_time" , "i64", 0, 0, 0},
    field_entry{"sections" , "array<refrain::storage::section_record>", 0, 0, 0},
    field_entry{"heightmaps" , "array<refrain::storage::heightmap_record>", 0, 0, 0},
    field_entry{"block_ticks" , "array<refrain::storage::saved_tick>", 0, 0, 0},
    field_entry{"fluid_ticks" , "array<refrain::storage::saved_tick>", 0, 0, 0},
    field_entry{"block_entities" , "array<bytes>", 0, 0, 0},
    field_entry{"structures" , "bytes", 0, 0, 0},
    field_entry{"post_processing" , "array<array<i16>>", 0, 0, 0},
    field_entry{"blending" , "bytes", 0, 0, 0},
    field_entry{"extra" , "bytes", 0, 0, 0},
    field_entry{"extensions" , "array<bytes>", 0, 0, 0},
    field_entry{"y_pos" , "i32", 0, 0, 0},
    field_entry{"light_sections" , "array<refrain::storage::light_section>", 0, 0, 0},
    field_entry{"entities" , "array<refrain::storage::entity_record>", 0, 0, 0},
    field_entry{"light_correct" , "bool", 0, 0, 0, std::string_view{"false", 5}},
    field_entry{"light_table" , "u64", 0, 0, 0, std::string_view{"0", 1}},
};
} // namespace detail

inline constexpr std::array<type_entry, 478> types{
    type_entry{"refrain::core::core_error", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_core_core_error_values}},
    type_entry{"refrain::core::chunk_status", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_core_chunk_status_values}},
    type_entry{"refrain::core::block_face", 1, 1, 1, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_core_block_face_values}},
    type_entry{"refrain::core::chunk_pos", 0, 12, 4, std::span<const field_entry>{detail::refrain_core_chunk_pos_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::core::block_pos", 0, 16, 4, std::span<const field_entry>{detail::refrain_core_block_pos_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::core::chunk_section_view", 0, 32, 8, std::span<const field_entry>{detail::refrain_core_chunk_section_view_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::core::chunk_view", 0, 40, 8, std::span<const field_entry>{detail::refrain_core_chunk_view_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::core::block_change", 0, 28, 4, std::span<const field_entry>{detail::refrain_core_block_change_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::core::chunk_buffer", 0, 40, 8, std::span<const field_entry>{detail::refrain_core_chunk_buffer_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::host::core::host_error", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_host_core_host_error_values}},
    type_entry{"refrain::host::core::host_version", 0, 16, 4, std::span<const field_entry>{detail::refrain_host_core_host_version_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::host::core::provider_ref", 0, 32, 8, std::span<const field_entry>{detail::refrain_host_core_provider_ref_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::host::core::provider_handle", 0, 56, 8, std::span<const field_entry>{detail::refrain_host_core_provider_handle_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::host::kernel::kernel_error", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_host_kernel_kernel_error_values}},
    type_entry{"refrain::host::metadata::metadata_error", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_host_metadata_metadata_error_values}},
    type_entry{"refrain::host::metadata::type_kind", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_host_metadata_type_kind_values}},
    type_entry{"refrain::host::metadata::type_info", 0, 48, 8, std::span<const field_entry>{detail::refrain_host_metadata_type_info_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::host::metadata::field_info", 0, 56, 8, std::span<const field_entry>{detail::refrain_host_metadata_field_info_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::host::metadata::enum_value_info", 0, 32, 8, std::span<const field_entry>{detail::refrain_host_metadata_enum_value_info_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::host::metadata::contract_info", 0, 64, 8, std::span<const field_entry>{detail::refrain_host_metadata_contract_info_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::host::platform::platform_error", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_host_platform_platform_error_values}},
    type_entry{"refrain::host::platform::file_open_flags", 2, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_host_platform_file_open_flags_values}},
    type_entry{"refrain::protocol::v777::common::known_pack", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_common_known_pack_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::common::chat_visibility", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_protocol_v777_common_chat_visibility_values}},
    type_entry{"refrain::protocol::v777::common::humanoid_arm", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_protocol_v777_common_humanoid_arm_values}},
    type_entry{"refrain::protocol::v777::common::particle_status", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_protocol_v777_common_particle_status_values}},
    type_entry{"refrain::protocol::v777::common::client_information_data", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_common_client_information_data_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::common::resource_pack_action", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_protocol_v777_common_resource_pack_action_values}},
    type_entry{"refrain::protocol::v777::configuration::clientbound::custom_payload", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_clientbound_custom_payload_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::clientbound::finish_configuration", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_clientbound_finish_configuration_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::clientbound::keep_alive", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_clientbound_keep_alive_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::clientbound::ping", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_clientbound_ping_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::clientbound::update_enabled_features", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_clientbound_update_enabled_features_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::clientbound::select_known_packs", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_clientbound_select_known_packs_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::clientbound::cookie_request", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_clientbound_cookie_request_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::clientbound::disconnect", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_clientbound_disconnect_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::clientbound::reset_chat", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_clientbound_reset_chat_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::clientbound::registry_data", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_clientbound_registry_data_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::clientbound::resource_pack_pop", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_clientbound_resource_pack_pop_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::clientbound::resource_pack_push", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_clientbound_resource_pack_push_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::clientbound::post_effects", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_clientbound_post_effects_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::clientbound::store_cookie", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_clientbound_store_cookie_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::clientbound::transfer", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_clientbound_transfer_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::clientbound::update_tags", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_clientbound_update_tags_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::clientbound::custom_report_details", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_clientbound_custom_report_details_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::clientbound::server_links", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_clientbound_server_links_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::clientbound::clear_dialog", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_clientbound_clear_dialog_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::clientbound::show_dialog", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_clientbound_show_dialog_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::clientbound::code_of_conduct", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_clientbound_code_of_conduct_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::serverbound::client_information", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_serverbound_client_information_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::serverbound::cookie_response", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_serverbound_cookie_response_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::serverbound::custom_payload", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_serverbound_custom_payload_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::serverbound::finish_configuration", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_serverbound_finish_configuration_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::serverbound::keep_alive", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_serverbound_keep_alive_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::serverbound::pong", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_serverbound_pong_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::serverbound::resource_pack", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_serverbound_resource_pack_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::serverbound::select_known_packs", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_serverbound_select_known_packs_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::serverbound::accept_code_of_conduct", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_serverbound_accept_code_of_conduct_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::configuration::serverbound::custom_click_action", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_configuration_serverbound_custom_click_action_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::handshake::serverbound::intention", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_handshake_serverbound_intention_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::login::clientbound::profile_property", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_login_clientbound_profile_property_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::login::clientbound::login_disconnect", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_login_clientbound_login_disconnect_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::login::clientbound::hello", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_login_clientbound_hello_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::login::clientbound::login_finished", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_login_clientbound_login_finished_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::login::clientbound::login_compression", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_login_clientbound_login_compression_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::login::clientbound::custom_query", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_login_clientbound_custom_query_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::login::clientbound::cookie_request", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_login_clientbound_cookie_request_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::login::serverbound::hello", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_login_serverbound_hello_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::login::serverbound::key", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_login_serverbound_key_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::login::serverbound::login_acknowledged", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_login_serverbound_login_acknowledged_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::login::serverbound::custom_query_answer", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_login_serverbound_custom_query_answer_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::login::serverbound::cookie_response", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_login_serverbound_cookie_response_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::global_pos", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_global_pos_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::spawn_info", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_spawn_info_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::clock_update", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_clock_update_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::block_changed_ack", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_block_changed_ack_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::block_update", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_block_update_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::change_difficulty", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_change_difficulty_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::chunk_batch_finished", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_chunk_batch_finished_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::chunk_batch_start", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_chunk_batch_start_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::entity_event", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_entity_event_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::game_event", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_game_event_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::initialize_border", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_initialize_border_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::keep_alive", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_keep_alive_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::login", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_login_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::player_abilities", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_player_abilities_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::player_position", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_player_position_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_default_spawn_position", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_default_spawn_position_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_held_slot", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_held_slot_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_chunk_cache_center", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_chunk_cache_center_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_chunk_cache_radius", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_chunk_cache_radius_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_time", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_time_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::bundle_delimiter", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_bundle_delimiter_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::add_entity", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_add_entity_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::animate", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_animate_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::award_stats", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_award_stats_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::block_destruction", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_block_destruction_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::block_entity_data", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_block_entity_data_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::block_event", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_block_event_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::boss_event", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_boss_event_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::chunks_biomes", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_chunks_biomes_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::clear_titles", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_clear_titles_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::command_suggestions", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_command_suggestions_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::commands", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_commands_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::container_close", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_container_close_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::container_set_content", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_container_set_content_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::container_set_data", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_container_set_data_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::container_set_slot", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_container_set_slot_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::cookie_request", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_cookie_request_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::cooldown", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_cooldown_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::custom_chat_completions", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_custom_chat_completions_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::custom_payload", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_custom_payload_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::damage_event", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_damage_event_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::debug_block_value", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_debug_block_value_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::debug_chunk_value", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_debug_chunk_value_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::debug_entity_value", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_debug_entity_value_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::debug_event", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_debug_event_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::debug_sample", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_debug_sample_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::delete_chat", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_delete_chat_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::disconnect", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_disconnect_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::disguised_chat", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_disguised_chat_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::entity_position_sync", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_entity_position_sync_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::explode", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_explode_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::add_transient_block", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_add_transient_block_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::forget_level_chunk", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_forget_level_chunk_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::game_rule_values", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_game_rule_values_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::game_test_highlight_pos", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_game_test_highlight_pos_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::mount_screen_open", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_mount_screen_open_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::hurt_animation", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_hurt_animation_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::level_chunk_with_light", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_level_chunk_with_light_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::level_event", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_level_event_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::level_particles", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_level_particles_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::light_update", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_light_update_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::low_disk_space_warning", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_low_disk_space_warning_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::map_item_data", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_map_item_data_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::merchant_offers", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_merchant_offers_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::move_entity_pos", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_move_entity_pos_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::move_entity_pos_rot", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_move_entity_pos_rot_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::move_minecart_along_track", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_move_minecart_along_track_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::move_entity_rot", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_move_entity_rot_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::move_vehicle", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_move_vehicle_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::open_book", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_open_book_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::open_screen", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_open_screen_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::open_sign_editor", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_open_sign_editor_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::ping", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_ping_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::pong_response", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_pong_response_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::place_ghost_recipe", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_place_ghost_recipe_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::player_chat", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_player_chat_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::player_combat_end", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_player_combat_end_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::player_combat_enter", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_player_combat_enter_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::player_combat_kill", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_player_combat_kill_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::player_info_remove", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_player_info_remove_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::player_info_update", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_player_info_update_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::player_look_at", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_player_look_at_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::player_rotation", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_player_rotation_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::recipe_book_add", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_recipe_book_add_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::recipe_book_remove", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_recipe_book_remove_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::recipe_book_settings", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_recipe_book_settings_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::remove_entities", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_remove_entities_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::remove_mob_effect", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_remove_mob_effect_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::reset_score", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_reset_score_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::resource_pack_pop", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_resource_pack_pop_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::resource_pack_push", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_resource_pack_push_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::post_effects", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_post_effects_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::respawn", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_respawn_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::rotate_head", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_rotate_head_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::section_blocks_update", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_section_blocks_update_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::select_advancements_tab", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_select_advancements_tab_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::server_data", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_server_data_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_action_bar_text", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_action_bar_text_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_border_center", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_border_center_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_border_lerp_size", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_border_lerp_size_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_border_size", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_border_size_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_border_warning_delay", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_border_warning_delay_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_border_warning_distance", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_border_warning_distance_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_camera", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_camera_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_cursor_item", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_cursor_item_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_display_objective", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_display_objective_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_entity_data", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_entity_data_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_entity_link", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_entity_link_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_entity_motion", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_entity_motion_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_equipment", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_equipment_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_experience", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_experience_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_health", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_health_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_objective", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_objective_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_passengers", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_passengers_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_player_inventory", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_player_inventory_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_player_team", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_player_team_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_score", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_score_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_simulation_distance", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_simulation_distance_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_subtitle_text", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_subtitle_text_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_title_text", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_title_text_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::set_titles_animation", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_set_titles_animation_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::sound_entity", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_sound_entity_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::sound", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_sound_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::start_configuration", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_start_configuration_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::stop_sound", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_stop_sound_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::store_cookie", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_store_cookie_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::swing_animation", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_swing_animation_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::system_chat", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_system_chat_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::tab_list", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_tab_list_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::tag_query", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_tag_query_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::take_item_entity", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_take_item_entity_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::teleport_entity", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_teleport_entity_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::test_instance_block_status", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_test_instance_block_status_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::ticking_state", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_ticking_state_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::ticking_step", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_ticking_step_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::transfer", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_transfer_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::update_advancements", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_update_advancements_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::update_attributes", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_update_attributes_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::update_mob_effect", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_update_mob_effect_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::update_recipes", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_update_recipes_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::update_tags", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_update_tags_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::projectile_power", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_projectile_power_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::custom_report_details", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_custom_report_details_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::server_links", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_server_links_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::waypoint", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_waypoint_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::clear_dialog", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_clear_dialog_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::clientbound::show_dialog", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_clientbound_show_dialog_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::accept_teleportation", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_accept_teleportation_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::chat_command", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_chat_command_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::chat", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_chat_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::chunk_batch_received", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_chunk_batch_received_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::client_information", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_client_information_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::keep_alive", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_keep_alive_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::move_player_pos", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_move_player_pos_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::move_player_pos_rot", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_move_player_pos_rot_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::move_player_rot", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_move_player_rot_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::move_player_status_only", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_move_player_status_only_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::player_action", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_player_action_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::player_loaded", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_player_loaded_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::set_carried_item", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_set_carried_item_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::use_item_on", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_use_item_on_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::attack", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_attack_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::block_entity_tag_query", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_block_entity_tag_query_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::bundle_item_selected", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_bundle_item_selected_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::change_difficulty", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_change_difficulty_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::change_game_mode", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_change_game_mode_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::chat_ack", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_chat_ack_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::chat_command_signed", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_chat_command_signed_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::chat_session_update", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_chat_session_update_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::client_command", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_client_command_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::client_tick_end", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_client_tick_end_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::command_suggestion", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_command_suggestion_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::configuration_acknowledged", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_configuration_acknowledged_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::container_button_click", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_container_button_click_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::container_click", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_container_click_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::container_close", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_container_close_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::container_slot_state_changed", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_container_slot_state_changed_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::cookie_response", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_cookie_response_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::custom_payload", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_custom_payload_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::debug_subscription_request", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_debug_subscription_request_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::edit_book", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_edit_book_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::entity_tag_query", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_entity_tag_query_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::interact", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_interact_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::jigsaw_generate", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_jigsaw_generate_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::lock_difficulty", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_lock_difficulty_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::move_vehicle", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_move_vehicle_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::paddle_boat", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_paddle_boat_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::pick_item_from_block", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_pick_item_from_block_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::pick_item_from_entity", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_pick_item_from_entity_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::ping_request", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_ping_request_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::place_recipe", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_place_recipe_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::player_abilities", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_player_abilities_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::player_command", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_player_command_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::player_input", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_player_input_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::pong", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_pong_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::punch", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_punch_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::recipe_book_change_settings", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_recipe_book_change_settings_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::recipe_book_seen_recipe", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_recipe_book_seen_recipe_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::rename_item", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_rename_item_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::resource_pack", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_resource_pack_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::seen_advancements", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_seen_advancements_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::select_trade", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_select_trade_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::set_beacon", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_set_beacon_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::set_command_block", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_set_command_block_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::set_command_minecart", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_set_command_minecart_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::set_creative_mode_slot", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_set_creative_mode_slot_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::set_game_rule", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_set_game_rule_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::set_jigsaw_block", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_set_jigsaw_block_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::set_structure_block", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_set_structure_block_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::set_test_block", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_set_test_block_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::sign_update", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_sign_update_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::spectator_action", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_spectator_action_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::teleport_to_entity", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_teleport_to_entity_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::test_instance_block_action", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_test_instance_block_action_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::use_item", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_use_item_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::play::serverbound::custom_click_action", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_play_serverbound_custom_click_action_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::status::clientbound::status_response", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_status_clientbound_status_response_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::status::clientbound::pong_response", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_status_clientbound_pong_response_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::status::serverbound::status_request", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_status_serverbound_status_request_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::status::serverbound::ping_request", 4, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_status_serverbound_ping_request_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_at_entity_payload", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_at_entity_payload_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_entries_entry", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_entries_entry_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_message_signature", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_message_signature_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_optional_payload", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_optional_payload_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_attribute_snapshot", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_attribute_snapshot_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_get_values", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_get_values_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_entry_3", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_entry_3_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_argument_signatures", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_argument_signatures_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_update", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_update_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_data", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_data_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_entry_4", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_entry_4_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_data_3", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_data_3_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_untrusted_entry", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_untrusted_entry_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_chunk_biome_data", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_chunk_biome_data_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_entry", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_entry_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_chat_type_decoration", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_chat_type_decoration_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_chat_type", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_chat_type_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_bound", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_bound_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_packed_registry_entry", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_packed_registry_entry_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_sound_event", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_sound_event_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_explosion_particle_info", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_explosion_particle_info_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_block_entities_data", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_block_entities_data_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_clientbound_level_chunk_packet_data", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_clientbound_level_chunk_packet_data_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_light_data", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_light_data_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_global_pos", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_global_pos_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_common_player_spawn_info", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_common_player_spawn_info_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_map_decoration", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_map_decoration_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_lerp_steps", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_lerp_steps_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_packed", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_packed_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_body", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_body_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_entry_2", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_entry_2_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_recipe_display_id", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_recipe_display_id_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_type_settings", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_type_settings_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_book_settings", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_book_settings_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_network_payload", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_network_payload_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_swing_animation", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_swing_animation_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_advancement_holder", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_advancement_holder_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_added", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_added_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_weighted_entry", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_weighted_entry_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_position_and_rotation", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_position_and_rotation_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_position_move_rotation", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_position_move_rotation_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_vec3", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_vec3_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::protocol::v777::wire::wire_vec3i", 0, 0, 0, std::span<const field_entry>{detail::refrain_protocol_v777_wire_wire_vec3i_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::server::config::log_options", 0, 0, 0, std::span<const field_entry>{detail::refrain_server_config_log_options_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::server::config::host", 0, 0, 0, std::span<const field_entry>{detail::refrain_server_config_host_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::server::config::runtime", 0, 0, 0, std::span<const field_entry>{detail::refrain_server_config_runtime_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::server::config::world", 0, 0, 0, std::span<const field_entry>{detail::refrain_server_config_world_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::server::config::storage", 0, 0, 0, std::span<const field_entry>{detail::refrain_server_config_storage_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::server::config::status_options", 0, 0, 0, std::span<const field_entry>{detail::refrain_server_config_status_options_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::server::config::broadcast_options", 0, 0, 0, std::span<const field_entry>{detail::refrain_server_config_broadcast_options_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::server::config::stream_options", 0, 0, 0, std::span<const field_entry>{detail::refrain_server_config_stream_options_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::server::config::network", 0, 0, 0, std::span<const field_entry>{detail::refrain_server_config_network_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::server::config::permission_defaults", 0, 0, 0, std::span<const field_entry>{detail::refrain_server_config_permission_defaults_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::server::config::operator_rules", 0, 0, 0, std::span<const field_entry>{detail::refrain_server_config_operator_rules_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::server::config::operator_list", 0, 0, 0, std::span<const field_entry>{detail::refrain_server_config_operator_list_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::server::config::permissions", 0, 0, 0, std::span<const field_entry>{detail::refrain_server_config_permissions_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::server::config::signature_options", 0, 0, 0, std::span<const field_entry>{detail::refrain_server_config_signature_options_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::server::config::install_options", 0, 0, 0, std::span<const field_entry>{detail::refrain_server_config_install_options_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::server::config::key_rotation", 0, 0, 0, std::span<const field_entry>{detail::refrain_server_config_key_rotation_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::server::config::mods", 0, 0, 0, std::span<const field_entry>{detail::refrain_server_config_mods_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::server::config::lifecycle_options", 0, 0, 0, std::span<const field_entry>{detail::refrain_server_config_lifecycle_options_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::server::config::legacy_admin", 0, 0, 0, std::span<const field_entry>{detail::refrain_server_config_legacy_admin_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::server::config::mods_admin", 0, 0, 0, std::span<const field_entry>{detail::refrain_server_config_mods_admin_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::server::submods::console_config", 0, 0, 0, std::span<const field_entry>{detail::refrain_server_submods_console_config_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::server::submods::session_config", 0, 0, 0, std::span<const field_entry>{detail::refrain_server_submods_session_config_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::server::submods::status_config", 0, 0, 0, std::span<const field_entry>{detail::refrain_server_submods_status_config_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::server::submods::tab_config", 0, 0, 0, std::span<const field_entry>{detail::refrain_server_submods_tab_config_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::server::submods::broadcast_config", 0, 0, 0, std::span<const field_entry>{detail::refrain_server_submods_broadcast_config_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::server::submods::chunks_config", 0, 0, 0, std::span<const field_entry>{detail::refrain_server_submods_chunks_config_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::server::submods::commands_config", 0, 0, 0, std::span<const field_entry>{detail::refrain_server_submods_commands_config_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::data_packs::pack_kind", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_services_data_packs_pack_kind_values}},
    type_entry{"refrain::services::data_packs::pack_error", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_services_data_packs_pack_error_values}},
    type_entry{"refrain::services::data_packs::pack_source", 0, 32, 8, std::span<const field_entry>{detail::refrain_services_data_packs_pack_source_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::data_packs::pack_info", 0, 64, 8, std::span<const field_entry>{detail::refrain_services_data_packs_pack_info_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::mod_loader::mod_loader_unload", 1, 1, 1, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_services_mod_loader_mod_loader_unload_values}},
    type_entry{"refrain::services::mod_loader::mod_loader_error", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_services_mod_loader_mod_loader_error_values}},
    type_entry{"refrain::services::mod_loader::mod_unload_reason", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_services_mod_loader_mod_unload_reason_values}},
    type_entry{"refrain::services::mod_loader::mod_loader_capabilities", 0, 48, 8, std::span<const field_entry>{detail::refrain_services_mod_loader_mod_loader_capabilities_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::mod_loader::mod_entry_manifest", 0, 136, 8, std::span<const field_entry>{detail::refrain_services_mod_loader_mod_entry_manifest_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::mod_loader::mod_load_request", 0, 144, 8, std::span<const field_entry>{detail::refrain_services_mod_loader_mod_load_request_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::net_protocol::protocol_edition", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_services_net_protocol_protocol_edition_values}},
    type_entry{"refrain::services::net_protocol::protocol_error", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_services_net_protocol_protocol_error_values}},
    type_entry{"refrain::services::net_protocol::protocol_event", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_services_net_protocol_protocol_event_values}},
    type_entry{"refrain::services::net_protocol::connection_state", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_services_net_protocol_connection_state_values}},
    type_entry{"refrain::services::net_protocol::protocol_descriptor", 0, 72, 8, std::span<const field_entry>{detail::refrain_services_net_protocol_protocol_descriptor_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::net_protocol::frame_chunk", 0, 24, 8, std::span<const field_entry>{detail::refrain_services_net_protocol_frame_chunk_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::net_protocol::decoded_packet", 0, 40, 8, std::span<const field_entry>{detail::refrain_services_net_protocol_decoded_packet_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::net_protocol::protocol_version", 0, 24, 8, std::span<const field_entry>{detail::refrain_services_net_protocol_protocol_version_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::net_protocol::frame_header", 0, 12, 4, std::span<const field_entry>{detail::refrain_services_net_protocol_frame_header_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::net_protocol::packet_view", 0, 24, 8, std::span<const field_entry>{detail::refrain_services_net_protocol_packet_view_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::net_protocol::encoded_packet", 0, 24, 8, std::span<const field_entry>{detail::refrain_services_net_protocol_encoded_packet_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::net_protocol::connection_ref", 0, 16, 8, std::span<const field_entry>{detail::refrain_services_net_protocol_connection_ref_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::net_session::session_error", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_services_net_session_session_error_values}},
    type_entry{"refrain::services::net_session::session_profile", 0, 56, 8, std::span<const field_entry>{detail::refrain_services_net_session_session_profile_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::net_session::menu_click_result", 0, 64, 8, std::span<const field_entry>{detail::refrain_services_net_session_menu_click_result_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::net_translator::translation_error", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_services_net_translator_translation_error_values}},
    type_entry{"refrain::services::net_translator::translator_descriptor", 0, 72, 8, std::span<const field_entry>{detail::refrain_services_net_translator_translator_descriptor_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::net_translator::translation_request", 0, 48, 8, std::span<const field_entry>{detail::refrain_services_net_translator_translation_request_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::net_translator::translation_result", 0, 24, 8, std::span<const field_entry>{detail::refrain_services_net_translator_translation_result_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::permissions::subject_kind", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_services_permissions_subject_kind_values}},
    type_entry{"refrain::services::permissions::permission_context_entry", 0, 40, 8, std::span<const field_entry>{detail::refrain_services_permissions_permission_context_entry_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::permissions::permission_context", 0, 56, 8, std::span<const field_entry>{detail::refrain_services_permissions_permission_context_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::permissions::subject_ref", 0, 40, 8, std::span<const field_entry>{detail::refrain_services_permissions_subject_ref_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::permissions::permission_result", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_services_permissions_permission_result_values}},
    type_entry{"refrain::services::permissions::permission_query", 0, 128, 8, std::span<const field_entry>{detail::refrain_services_permissions_permission_query_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::permissions::permission_error", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_services_permissions_permission_error_values}},
    type_entry{"refrain::services::runtime::runtime_error", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_services_runtime_runtime_error_values}},
    type_entry{"refrain::services::runtime::runtime_config", 0, 200, 8, std::span<const field_entry>{detail::refrain_services_runtime_runtime_config_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::script_host::script_error", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_services_script_host_script_error_values}},
    type_entry{"refrain::services::script_host::script_call_request", 0, 56, 8, std::span<const field_entry>{detail::refrain_services_script_host_script_call_request_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::script_host::script_call_result", 0, 8, 4, std::span<const field_entry>{detail::refrain_services_script_host_script_call_result_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::session_lifecycle::player_info", 0, 48, 8, std::span<const field_entry>{detail::refrain_services_session_lifecycle_player_info_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::session_status::status_request", 0, 32, 8, std::span<const field_entry>{detail::refrain_services_session_status_status_request_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::session_status::status_view", 0, 32, 8, std::span<const field_entry>{detail::refrain_services_session_status_status_view_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::session_tab::tab_request", 0, 32, 8, std::span<const field_entry>{detail::refrain_services_session_tab_tab_request_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::session_tab::tab_view", 0, 40, 8, std::span<const field_entry>{detail::refrain_services_session_tab_tab_view_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::sim::sim_error", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_services_sim_sim_error_values}},
    type_entry{"refrain::services::sim::sim_config", 0, 72, 8, std::span<const field_entry>{detail::refrain_services_sim_sim_config_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::sim::sim_capabilities", 0, 8, 4, std::span<const field_entry>{detail::refrain_services_sim_sim_capabilities_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::sim::sim_aggregate", 0, 24, 8, std::span<const field_entry>{detail::refrain_services_sim_sim_aggregate_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::sim::player_info", 0, 160, 8, std::span<const field_entry>{detail::refrain_services_sim_player_info_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::sim::player_registration", 0, 104, 8, std::span<const field_entry>{detail::refrain_services_sim_player_registration_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::sim::item_rule", 0, 32, 8, std::span<const field_entry>{detail::refrain_services_sim_item_rule_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::sim::player_move_result", 0, 48, 8, std::span<const field_entry>{detail::refrain_services_sim_player_move_result_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::sim::entity_info", 0, 56, 8, std::span<const field_entry>{detail::refrain_services_sim_entity_info_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::sim::light_section_change", 0, 20, 4, std::span<const field_entry>{detail::refrain_services_sim_light_section_change_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::sim::block_edit_batch", 0, 24, 8, std::span<const field_entry>{detail::refrain_services_sim_block_edit_batch_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::sim::light_change_batch", 0, 24, 8, std::span<const field_entry>{detail::refrain_services_sim_light_change_batch_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::sim::damage_result", 1, 1, 1, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_services_sim_damage_result_values}},
    type_entry{"refrain::services::sim::inventory_enchantment", 0, 32, 8, std::span<const field_entry>{detail::refrain_services_sim_inventory_enchantment_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::sim::inventory_item", 0, 64, 8, std::span<const field_entry>{detail::refrain_services_sim_inventory_item_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::storage::storage_error", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_services_storage_storage_error_values}},
    type_entry{"refrain::services::storage::world_open_config", 0, 48, 8, std::span<const field_entry>{detail::refrain_services_storage_world_open_config_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::storage::storage_handle", 0, 56, 8, std::span<const field_entry>{detail::refrain_services_storage_storage_handle_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::storage::chunk_key", 0, 20, 4, std::span<const field_entry>{detail::refrain_services_storage_chunk_key_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::storage::chunk_read_result", 0, 24, 8, std::span<const field_entry>{detail::refrain_services_storage_chunk_read_result_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::storage::in_process_store", 0, 24, 8, std::span<const field_entry>{detail::refrain_services_storage_in_process_store_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::storage::storage_capabilities", 0, 8, 4, std::span<const field_entry>{detail::refrain_services_storage_storage_capabilities_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::transport::transport_error", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_services_transport_transport_error_values}},
    type_entry{"refrain::services::transport::transport_protocol", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_services_transport_transport_protocol_values}},
    type_entry{"refrain::services::transport::transport_event_kind", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_services_transport_transport_event_kind_values}},
    type_entry{"refrain::services::transport::transport_endpoint", 0, 32, 8, std::span<const field_entry>{detail::refrain_services_transport_transport_endpoint_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::transport::transport_descriptor", 0, 40, 8, std::span<const field_entry>{detail::refrain_services_transport_transport_descriptor_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::transport::transport_event", 0, 48, 8, std::span<const field_entry>{detail::refrain_services_transport_transport_event_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::world::world_error", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_services_world_world_error_values}},
    type_entry{"refrain::services::world::world_config", 0, 96, 8, std::span<const field_entry>{detail::refrain_services_world_world_config_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::world::world_capabilities", 0, 8, 4, std::span<const field_entry>{detail::refrain_services_world_world_capabilities_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::world::level_info", 0, 72, 8, std::span<const field_entry>{detail::refrain_services_world_level_info_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::world::level_projection", 0, 88, 8, std::span<const field_entry>{detail::refrain_services_world_level_projection_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::world::zstd_policy", 0, 24, 4, std::span<const field_entry>{detail::refrain_services_world_zstd_policy_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::world::ticket_kind", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_services_world_ticket_kind_values}},
    type_entry{"refrain::services::world::spawn_check", 0, 8, 4, std::span<const field_entry>{detail::refrain_services_world_spawn_check_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::world::surface_spawn", 0, 20, 4, std::span<const field_entry>{detail::refrain_services_world_surface_spawn_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::world::resident_column", 0, 20, 4, std::span<const field_entry>{detail::refrain_services_world_resident_column_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::world::chunk_payload", 0, 48, 8, std::span<const field_entry>{detail::refrain_services_world_chunk_payload_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::world::snapshot_payload", 0, 48, 8, std::span<const field_entry>{detail::refrain_services_world_snapshot_payload_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::world::snapshot_batch", 0, 24, 8, std::span<const field_entry>{detail::refrain_services_world_snapshot_batch_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::world::snapshot_capture_entry", 0, 40, 8, std::span<const field_entry>{detail::refrain_services_world_snapshot_capture_entry_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::world::snapshot_capture_batch", 0, 24, 8, std::span<const field_entry>{detail::refrain_services_world_snapshot_capture_batch_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::world::snapshot_encoded", 0, 24, 8, std::span<const field_entry>{detail::refrain_services_world_snapshot_encoded_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::world::snapshot_ack", 0, 24, 8, std::span<const field_entry>{detail::refrain_services_world_snapshot_ack_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::world::gameplay_settings", 0, 20, 4, std::span<const field_entry>{detail::refrain_services_world_gameplay_settings_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::world::clock_state", 0, 56, 8, std::span<const field_entry>{detail::refrain_services_world_clock_state_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::world::item_rule", 0, 32, 8, std::span<const field_entry>{detail::refrain_services_world_item_rule_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::world::object_store_stats", 0, 40, 8, std::span<const field_entry>{detail::refrain_services_world_object_store_stats_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::world::world_compact", 0, 96, 8, std::span<const field_entry>{detail::refrain_services_world_world_compact_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::world::palette_maintenance_report", 0, 64, 8, std::span<const field_entry>{detail::refrain_services_world_palette_maintenance_report_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::world_migration::world_migration_error", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_services_world_migration_world_migration_error_values}},
    type_entry{"refrain::services::world_migration::world_migration_capabilities", 0, 12, 4, std::span<const field_entry>{detail::refrain_services_world_migration_world_migration_capabilities_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::world_migration::world_migration_plan", 0, 16, 4, std::span<const field_entry>{detail::refrain_services_world_migration_world_migration_plan_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::world_migration::world_migration_request", 0, 40, 8, std::span<const field_entry>{detail::refrain_services_world_migration_world_migration_request_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::world_migration::world_migration_report", 0, 56, 8, std::span<const field_entry>{detail::refrain_services_world_migration_world_migration_report_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::worldgen::worldgen_error", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_services_worldgen_worldgen_error_values}},
    type_entry{"refrain::services::worldgen::gen_stage", 1, 4, 4, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_services_worldgen_gen_stage_values}},
    type_entry{"refrain::services::worldgen::worldgen_config", 0, 40, 8, std::span<const field_entry>{detail::refrain_services_worldgen_worldgen_config_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::services::worldgen::generate_outcome", 0, 24, 8, std::span<const field_entry>{detail::refrain_services_worldgen_generate_outcome_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::storage::chunk_status", 1, 1, 1, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_storage_chunk_status_values}},
    type_entry{"refrain::storage::section_kind", 1, 1, 1, std::span<const field_entry>{}, std::span<const enum_value_entry>{detail::refrain_storage_section_kind_values}},
    type_entry{"refrain::storage::block_pos", 0, 0, 0, std::span<const field_entry>{detail::refrain_storage_block_pos_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::storage::palette_entry", 0, 0, 0, std::span<const field_entry>{detail::refrain_storage_palette_entry_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::storage::section_record", 0, 0, 0, std::span<const field_entry>{detail::refrain_storage_section_record_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::storage::light_section", 0, 0, 0, std::span<const field_entry>{detail::refrain_storage_light_section_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::storage::heightmap_record", 0, 0, 0, std::span<const field_entry>{detail::refrain_storage_heightmap_record_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::storage::saved_tick", 0, 0, 0, std::span<const field_entry>{detail::refrain_storage_saved_tick_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::storage::entity_record", 0, 0, 0, std::span<const field_entry>{detail::refrain_storage_entity_record_fields}, std::span<const enum_value_entry>{}},
    type_entry{"refrain::storage::chunk", 3, 0, 0, std::span<const field_entry>{detail::refrain_storage_chunk_fields}, std::span<const enum_value_entry>{}},
};

inline constexpr std::array<schema_source_entry, 478> schema_sources{
    schema_source_entry{"idl/refrain/core.ridl", "refrain::core::block_change"},
    schema_source_entry{"idl/refrain/core.ridl", "refrain::core::block_face"},
    schema_source_entry{"idl/refrain/core.ridl", "refrain::core::block_pos"},
    schema_source_entry{"idl/refrain/core.ridl", "refrain::core::chunk_buffer"},
    schema_source_entry{"idl/refrain/core.ridl", "refrain::core::chunk_pos"},
    schema_source_entry{"idl/refrain/core.ridl", "refrain::core::chunk_section_view"},
    schema_source_entry{"idl/refrain/core.ridl", "refrain::core::chunk_status"},
    schema_source_entry{"idl/refrain/core.ridl", "refrain::core::chunk_view"},
    schema_source_entry{"idl/refrain/core.ridl", "refrain::core::core_error"},
    schema_source_entry{"idl/refrain/host/core.ridl", "refrain::host::core::host_error"},
    schema_source_entry{"idl/refrain/host/core.ridl", "refrain::host::core::host_version"},
    schema_source_entry{"idl/refrain/host/core.ridl", "refrain::host::core::provider_handle"},
    schema_source_entry{"idl/refrain/host/core.ridl", "refrain::host::core::provider_ref"},
    schema_source_entry{"idl/refrain/host/kernel.ridl", "refrain::host::kernel::kernel_error"},
    schema_source_entry{"idl/refrain/host/metadata.ridl", "refrain::host::metadata::contract_info"},
    schema_source_entry{"idl/refrain/host/metadata.ridl", "refrain::host::metadata::enum_value_info"},
    schema_source_entry{"idl/refrain/host/metadata.ridl", "refrain::host::metadata::field_info"},
    schema_source_entry{"idl/refrain/host/metadata.ridl", "refrain::host::metadata::metadata_error"},
    schema_source_entry{"idl/refrain/host/metadata.ridl", "refrain::host::metadata::type_info"},
    schema_source_entry{"idl/refrain/host/metadata.ridl", "refrain::host::metadata::type_kind"},
    schema_source_entry{"idl/refrain/host/platform.ridl", "refrain::host::platform::file_open_flags"},
    schema_source_entry{"idl/refrain/host/platform.ridl", "refrain::host::platform::platform_error"},
    schema_source_entry{"idl/refrain/services/data_packs.ridl", "refrain::services::data_packs::pack_error"},
    schema_source_entry{"idl/refrain/services/data_packs.ridl", "refrain::services::data_packs::pack_info"},
    schema_source_entry{"idl/refrain/services/data_packs.ridl", "refrain::services::data_packs::pack_kind"},
    schema_source_entry{"idl/refrain/services/data_packs.ridl", "refrain::services::data_packs::pack_source"},
    schema_source_entry{"idl/refrain/services/mod_loader.ridl", "refrain::services::mod_loader::mod_entry_manifest"},
    schema_source_entry{"idl/refrain/services/mod_loader.ridl", "refrain::services::mod_loader::mod_load_request"},
    schema_source_entry{"idl/refrain/services/mod_loader.ridl", "refrain::services::mod_loader::mod_loader_capabilities"},
    schema_source_entry{"idl/refrain/services/mod_loader.ridl", "refrain::services::mod_loader::mod_loader_error"},
    schema_source_entry{"idl/refrain/services/mod_loader.ridl", "refrain::services::mod_loader::mod_loader_unload"},
    schema_source_entry{"idl/refrain/services/mod_loader.ridl", "refrain::services::mod_loader::mod_unload_reason"},
    schema_source_entry{"idl/refrain/services/net_protocol.ridl", "refrain::services::net_protocol::connection_ref"},
    schema_source_entry{"idl/refrain/services/net_protocol.ridl", "refrain::services::net_protocol::connection_state"},
    schema_source_entry{"idl/refrain/services/net_protocol.ridl", "refrain::services::net_protocol::decoded_packet"},
    schema_source_entry{"idl/refrain/services/net_protocol.ridl", "refrain::services::net_protocol::encoded_packet"},
    schema_source_entry{"idl/refrain/services/net_protocol.ridl", "refrain::services::net_protocol::frame_chunk"},
    schema_source_entry{"idl/refrain/services/net_protocol.ridl", "refrain::services::net_protocol::frame_header"},
    schema_source_entry{"idl/refrain/services/net_protocol.ridl", "refrain::services::net_protocol::packet_view"},
    schema_source_entry{"idl/refrain/services/net_protocol.ridl", "refrain::services::net_protocol::protocol_descriptor"},
    schema_source_entry{"idl/refrain/services/net_protocol.ridl", "refrain::services::net_protocol::protocol_edition"},
    schema_source_entry{"idl/refrain/services/net_protocol.ridl", "refrain::services::net_protocol::protocol_error"},
    schema_source_entry{"idl/refrain/services/net_protocol.ridl", "refrain::services::net_protocol::protocol_event"},
    schema_source_entry{"idl/refrain/services/net_protocol.ridl", "refrain::services::net_protocol::protocol_version"},
    schema_source_entry{"idl/refrain/services/net_session.ridl", "refrain::services::net_session::menu_click_result"},
    schema_source_entry{"idl/refrain/services/net_session.ridl", "refrain::services::net_session::session_error"},
    schema_source_entry{"idl/refrain/services/net_session.ridl", "refrain::services::net_session::session_profile"},
    schema_source_entry{"idl/refrain/services/net_translator.ridl", "refrain::services::net_translator::translation_error"},
    schema_source_entry{"idl/refrain/services/net_translator.ridl", "refrain::services::net_translator::translation_request"},
    schema_source_entry{"idl/refrain/services/net_translator.ridl", "refrain::services::net_translator::translation_result"},
    schema_source_entry{"idl/refrain/services/net_translator.ridl", "refrain::services::net_translator::translator_descriptor"},
    schema_source_entry{"idl/refrain/services/permissions.ridl", "refrain::services::permissions::permission_context"},
    schema_source_entry{"idl/refrain/services/permissions.ridl", "refrain::services::permissions::permission_context_entry"},
    schema_source_entry{"idl/refrain/services/permissions.ridl", "refrain::services::permissions::permission_error"},
    schema_source_entry{"idl/refrain/services/permissions.ridl", "refrain::services::permissions::permission_query"},
    schema_source_entry{"idl/refrain/services/permissions.ridl", "refrain::services::permissions::permission_result"},
    schema_source_entry{"idl/refrain/services/permissions.ridl", "refrain::services::permissions::subject_kind"},
    schema_source_entry{"idl/refrain/services/permissions.ridl", "refrain::services::permissions::subject_ref"},
    schema_source_entry{"idl/refrain/services/runtime.ridl", "refrain::services::runtime::runtime_config"},
    schema_source_entry{"idl/refrain/services/runtime.ridl", "refrain::services::runtime::runtime_error"},
    schema_source_entry{"idl/refrain/services/script_host.ridl", "refrain::services::script_host::script_call_request"},
    schema_source_entry{"idl/refrain/services/script_host.ridl", "refrain::services::script_host::script_call_result"},
    schema_source_entry{"idl/refrain/services/script_host.ridl", "refrain::services::script_host::script_error"},
    schema_source_entry{"idl/refrain/services/session_lifecycle.ridl", "refrain::services::session_lifecycle::player_info"},
    schema_source_entry{"idl/refrain/services/session_status.ridl", "refrain::services::session_status::status_request"},
    schema_source_entry{"idl/refrain/services/session_status.ridl", "refrain::services::session_status::status_view"},
    schema_source_entry{"idl/refrain/services/session_tab.ridl", "refrain::services::session_tab::tab_request"},
    schema_source_entry{"idl/refrain/services/session_tab.ridl", "refrain::services::session_tab::tab_view"},
    schema_source_entry{"idl/refrain/services/sim.ridl", "refrain::services::sim::block_edit_batch"},
    schema_source_entry{"idl/refrain/services/sim.ridl", "refrain::services::sim::damage_result"},
    schema_source_entry{"idl/refrain/services/sim.ridl", "refrain::services::sim::entity_info"},
    schema_source_entry{"idl/refrain/services/sim.ridl", "refrain::services::sim::inventory_enchantment"},
    schema_source_entry{"idl/refrain/services/sim.ridl", "refrain::services::sim::inventory_item"},
    schema_source_entry{"idl/refrain/services/sim.ridl", "refrain::services::sim::item_rule"},
    schema_source_entry{"idl/refrain/services/sim.ridl", "refrain::services::sim::light_change_batch"},
    schema_source_entry{"idl/refrain/services/sim.ridl", "refrain::services::sim::light_section_change"},
    schema_source_entry{"idl/refrain/services/sim.ridl", "refrain::services::sim::player_info"},
    schema_source_entry{"idl/refrain/services/sim.ridl", "refrain::services::sim::player_move_result"},
    schema_source_entry{"idl/refrain/services/sim.ridl", "refrain::services::sim::player_registration"},
    schema_source_entry{"idl/refrain/services/sim.ridl", "refrain::services::sim::sim_aggregate"},
    schema_source_entry{"idl/refrain/services/sim.ridl", "refrain::services::sim::sim_capabilities"},
    schema_source_entry{"idl/refrain/services/sim.ridl", "refrain::services::sim::sim_config"},
    schema_source_entry{"idl/refrain/services/sim.ridl", "refrain::services::sim::sim_error"},
    schema_source_entry{"idl/refrain/services/storage.ridl", "refrain::services::storage::chunk_key"},
    schema_source_entry{"idl/refrain/services/storage.ridl", "refrain::services::storage::chunk_read_result"},
    schema_source_entry{"idl/refrain/services/storage.ridl", "refrain::services::storage::in_process_store"},
    schema_source_entry{"idl/refrain/services/storage.ridl", "refrain::services::storage::storage_capabilities"},
    schema_source_entry{"idl/refrain/services/storage.ridl", "refrain::services::storage::storage_error"},
    schema_source_entry{"idl/refrain/services/storage.ridl", "refrain::services::storage::storage_handle"},
    schema_source_entry{"idl/refrain/services/storage.ridl", "refrain::services::storage::world_open_config"},
    schema_source_entry{"idl/refrain/services/transport.ridl", "refrain::services::transport::transport_descriptor"},
    schema_source_entry{"idl/refrain/services/transport.ridl", "refrain::services::transport::transport_endpoint"},
    schema_source_entry{"idl/refrain/services/transport.ridl", "refrain::services::transport::transport_error"},
    schema_source_entry{"idl/refrain/services/transport.ridl", "refrain::services::transport::transport_event"},
    schema_source_entry{"idl/refrain/services/transport.ridl", "refrain::services::transport::transport_event_kind"},
    schema_source_entry{"idl/refrain/services/transport.ridl", "refrain::services::transport::transport_protocol"},
    schema_source_entry{"idl/refrain/services/world.ridl", "refrain::services::world::chunk_payload"},
    schema_source_entry{"idl/refrain/services/world.ridl", "refrain::services::world::clock_state"},
    schema_source_entry{"idl/refrain/services/world.ridl", "refrain::services::world::gameplay_settings"},
    schema_source_entry{"idl/refrain/services/world.ridl", "refrain::services::world::item_rule"},
    schema_source_entry{"idl/refrain/services/world.ridl", "refrain::services::world::level_info"},
    schema_source_entry{"idl/refrain/services/world.ridl", "refrain::services::world::level_projection"},
    schema_source_entry{"idl/refrain/services/world.ridl", "refrain::services::world::object_store_stats"},
    schema_source_entry{"idl/refrain/services/world.ridl", "refrain::services::world::palette_maintenance_report"},
    schema_source_entry{"idl/refrain/services/world.ridl", "refrain::services::world::resident_column"},
    schema_source_entry{"idl/refrain/services/world.ridl", "refrain::services::world::snapshot_ack"},
    schema_source_entry{"idl/refrain/services/world.ridl", "refrain::services::world::snapshot_batch"},
    schema_source_entry{"idl/refrain/services/world.ridl", "refrain::services::world::snapshot_capture_batch"},
    schema_source_entry{"idl/refrain/services/world.ridl", "refrain::services::world::snapshot_capture_entry"},
    schema_source_entry{"idl/refrain/services/world.ridl", "refrain::services::world::snapshot_encoded"},
    schema_source_entry{"idl/refrain/services/world.ridl", "refrain::services::world::snapshot_payload"},
    schema_source_entry{"idl/refrain/services/world.ridl", "refrain::services::world::spawn_check"},
    schema_source_entry{"idl/refrain/services/world.ridl", "refrain::services::world::surface_spawn"},
    schema_source_entry{"idl/refrain/services/world.ridl", "refrain::services::world::ticket_kind"},
    schema_source_entry{"idl/refrain/services/world.ridl", "refrain::services::world::world_capabilities"},
    schema_source_entry{"idl/refrain/services/world.ridl", "refrain::services::world::world_compact"},
    schema_source_entry{"idl/refrain/services/world.ridl", "refrain::services::world::world_config"},
    schema_source_entry{"idl/refrain/services/world.ridl", "refrain::services::world::world_error"},
    schema_source_entry{"idl/refrain/services/world.ridl", "refrain::services::world::zstd_policy"},
    schema_source_entry{"idl/refrain/services/world_migration.ridl", "refrain::services::world_migration::world_migration_capabilities"},
    schema_source_entry{"idl/refrain/services/world_migration.ridl", "refrain::services::world_migration::world_migration_error"},
    schema_source_entry{"idl/refrain/services/world_migration.ridl", "refrain::services::world_migration::world_migration_plan"},
    schema_source_entry{"idl/refrain/services/world_migration.ridl", "refrain::services::world_migration::world_migration_report"},
    schema_source_entry{"idl/refrain/services/world_migration.ridl", "refrain::services::world_migration::world_migration_request"},
    schema_source_entry{"idl/refrain/services/worldgen.ridl", "refrain::services::worldgen::gen_stage"},
    schema_source_entry{"idl/refrain/services/worldgen.ridl", "refrain::services::worldgen::generate_outcome"},
    schema_source_entry{"idl/refrain/services/worldgen.ridl", "refrain::services::worldgen::worldgen_config"},
    schema_source_entry{"idl/refrain/services/worldgen.ridl", "refrain::services::worldgen::worldgen_error"},
    schema_source_entry{"schema/protocol/777/common.rsc", "refrain::protocol::v777::common::chat_visibility"},
    schema_source_entry{"schema/protocol/777/common.rsc", "refrain::protocol::v777::common::client_information_data"},
    schema_source_entry{"schema/protocol/777/common.rsc", "refrain::protocol::v777::common::humanoid_arm"},
    schema_source_entry{"schema/protocol/777/common.rsc", "refrain::protocol::v777::common::known_pack"},
    schema_source_entry{"schema/protocol/777/common.rsc", "refrain::protocol::v777::common::particle_status"},
    schema_source_entry{"schema/protocol/777/common.rsc", "refrain::protocol::v777::common::resource_pack_action"},
    schema_source_entry{"schema/protocol/777/configuration_clientbound.rsc", "refrain::protocol::v777::configuration::clientbound::clear_dialog"},
    schema_source_entry{"schema/protocol/777/configuration_clientbound.rsc", "refrain::protocol::v777::configuration::clientbound::code_of_conduct"},
    schema_source_entry{"schema/protocol/777/configuration_clientbound.rsc", "refrain::protocol::v777::configuration::clientbound::cookie_request"},
    schema_source_entry{"schema/protocol/777/configuration_clientbound.rsc", "refrain::protocol::v777::configuration::clientbound::custom_payload"},
    schema_source_entry{"schema/protocol/777/configuration_clientbound.rsc", "refrain::protocol::v777::configuration::clientbound::custom_report_details"},
    schema_source_entry{"schema/protocol/777/configuration_clientbound.rsc", "refrain::protocol::v777::configuration::clientbound::disconnect"},
    schema_source_entry{"schema/protocol/777/configuration_clientbound.rsc", "refrain::protocol::v777::configuration::clientbound::finish_configuration"},
    schema_source_entry{"schema/protocol/777/configuration_clientbound.rsc", "refrain::protocol::v777::configuration::clientbound::keep_alive"},
    schema_source_entry{"schema/protocol/777/configuration_clientbound.rsc", "refrain::protocol::v777::configuration::clientbound::ping"},
    schema_source_entry{"schema/protocol/777/configuration_clientbound.rsc", "refrain::protocol::v777::configuration::clientbound::post_effects"},
    schema_source_entry{"schema/protocol/777/configuration_clientbound.rsc", "refrain::protocol::v777::configuration::clientbound::registry_data"},
    schema_source_entry{"schema/protocol/777/configuration_clientbound.rsc", "refrain::protocol::v777::configuration::clientbound::reset_chat"},
    schema_source_entry{"schema/protocol/777/configuration_clientbound.rsc", "refrain::protocol::v777::configuration::clientbound::resource_pack_pop"},
    schema_source_entry{"schema/protocol/777/configuration_clientbound.rsc", "refrain::protocol::v777::configuration::clientbound::resource_pack_push"},
    schema_source_entry{"schema/protocol/777/configuration_clientbound.rsc", "refrain::protocol::v777::configuration::clientbound::select_known_packs"},
    schema_source_entry{"schema/protocol/777/configuration_clientbound.rsc", "refrain::protocol::v777::configuration::clientbound::server_links"},
    schema_source_entry{"schema/protocol/777/configuration_clientbound.rsc", "refrain::protocol::v777::configuration::clientbound::show_dialog"},
    schema_source_entry{"schema/protocol/777/configuration_clientbound.rsc", "refrain::protocol::v777::configuration::clientbound::store_cookie"},
    schema_source_entry{"schema/protocol/777/configuration_clientbound.rsc", "refrain::protocol::v777::configuration::clientbound::transfer"},
    schema_source_entry{"schema/protocol/777/configuration_clientbound.rsc", "refrain::protocol::v777::configuration::clientbound::update_enabled_features"},
    schema_source_entry{"schema/protocol/777/configuration_clientbound.rsc", "refrain::protocol::v777::configuration::clientbound::update_tags"},
    schema_source_entry{"schema/protocol/777/configuration_serverbound.rsc", "refrain::protocol::v777::configuration::serverbound::accept_code_of_conduct"},
    schema_source_entry{"schema/protocol/777/configuration_serverbound.rsc", "refrain::protocol::v777::configuration::serverbound::client_information"},
    schema_source_entry{"schema/protocol/777/configuration_serverbound.rsc", "refrain::protocol::v777::configuration::serverbound::cookie_response"},
    schema_source_entry{"schema/protocol/777/configuration_serverbound.rsc", "refrain::protocol::v777::configuration::serverbound::custom_click_action"},
    schema_source_entry{"schema/protocol/777/configuration_serverbound.rsc", "refrain::protocol::v777::configuration::serverbound::custom_payload"},
    schema_source_entry{"schema/protocol/777/configuration_serverbound.rsc", "refrain::protocol::v777::configuration::serverbound::finish_configuration"},
    schema_source_entry{"schema/protocol/777/configuration_serverbound.rsc", "refrain::protocol::v777::configuration::serverbound::keep_alive"},
    schema_source_entry{"schema/protocol/777/configuration_serverbound.rsc", "refrain::protocol::v777::configuration::serverbound::pong"},
    schema_source_entry{"schema/protocol/777/configuration_serverbound.rsc", "refrain::protocol::v777::configuration::serverbound::resource_pack"},
    schema_source_entry{"schema/protocol/777/configuration_serverbound.rsc", "refrain::protocol::v777::configuration::serverbound::select_known_packs"},
    schema_source_entry{"schema/protocol/777/handshake_serverbound.rsc", "refrain::protocol::v777::handshake::serverbound::intention"},
    schema_source_entry{"schema/protocol/777/login_clientbound.rsc", "refrain::protocol::v777::login::clientbound::cookie_request"},
    schema_source_entry{"schema/protocol/777/login_clientbound.rsc", "refrain::protocol::v777::login::clientbound::custom_query"},
    schema_source_entry{"schema/protocol/777/login_clientbound.rsc", "refrain::protocol::v777::login::clientbound::hello"},
    schema_source_entry{"schema/protocol/777/login_clientbound.rsc", "refrain::protocol::v777::login::clientbound::login_compression"},
    schema_source_entry{"schema/protocol/777/login_clientbound.rsc", "refrain::protocol::v777::login::clientbound::login_disconnect"},
    schema_source_entry{"schema/protocol/777/login_clientbound.rsc", "refrain::protocol::v777::login::clientbound::login_finished"},
    schema_source_entry{"schema/protocol/777/login_clientbound.rsc", "refrain::protocol::v777::login::clientbound::profile_property"},
    schema_source_entry{"schema/protocol/777/login_serverbound.rsc", "refrain::protocol::v777::login::serverbound::cookie_response"},
    schema_source_entry{"schema/protocol/777/login_serverbound.rsc", "refrain::protocol::v777::login::serverbound::custom_query_answer"},
    schema_source_entry{"schema/protocol/777/login_serverbound.rsc", "refrain::protocol::v777::login::serverbound::hello"},
    schema_source_entry{"schema/protocol/777/login_serverbound.rsc", "refrain::protocol::v777::login::serverbound::key"},
    schema_source_entry{"schema/protocol/777/login_serverbound.rsc", "refrain::protocol::v777::login::serverbound::login_acknowledged"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::add_entity"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::add_transient_block"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::animate"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::award_stats"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::block_changed_ack"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::block_destruction"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::block_entity_data"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::block_event"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::block_update"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::boss_event"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::bundle_delimiter"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::change_difficulty"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::chunk_batch_finished"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::chunk_batch_start"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::chunks_biomes"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::clear_dialog"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::clear_titles"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::clock_update"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::command_suggestions"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::commands"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::container_close"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::container_set_content"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::container_set_data"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::container_set_slot"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::cookie_request"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::cooldown"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::custom_chat_completions"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::custom_payload"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::custom_report_details"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::damage_event"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::debug_block_value"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::debug_chunk_value"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::debug_entity_value"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::debug_event"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::debug_sample"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::delete_chat"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::disconnect"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::disguised_chat"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::entity_event"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::entity_position_sync"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::explode"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::forget_level_chunk"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::game_event"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::game_rule_values"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::game_test_highlight_pos"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::global_pos"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::hurt_animation"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::initialize_border"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::keep_alive"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::level_chunk_with_light"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::level_event"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::level_particles"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::light_update"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::login"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::low_disk_space_warning"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::map_item_data"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::merchant_offers"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::mount_screen_open"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::move_entity_pos"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::move_entity_pos_rot"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::move_entity_rot"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::move_minecart_along_track"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::move_vehicle"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::open_book"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::open_screen"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::open_sign_editor"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::ping"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::place_ghost_recipe"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::player_abilities"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::player_chat"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::player_combat_end"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::player_combat_enter"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::player_combat_kill"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::player_info_remove"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::player_info_update"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::player_look_at"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::player_position"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::player_rotation"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::pong_response"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::post_effects"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::projectile_power"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::recipe_book_add"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::recipe_book_remove"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::recipe_book_settings"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::remove_entities"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::remove_mob_effect"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::reset_score"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::resource_pack_pop"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::resource_pack_push"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::respawn"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::rotate_head"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::section_blocks_update"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::select_advancements_tab"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::server_data"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::server_links"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_action_bar_text"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_border_center"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_border_lerp_size"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_border_size"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_border_warning_delay"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_border_warning_distance"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_camera"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_chunk_cache_center"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_chunk_cache_radius"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_cursor_item"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_default_spawn_position"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_display_objective"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_entity_data"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_entity_link"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_entity_motion"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_equipment"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_experience"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_health"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_held_slot"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_objective"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_passengers"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_player_inventory"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_player_team"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_score"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_simulation_distance"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_subtitle_text"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_time"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_title_text"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::set_titles_animation"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::show_dialog"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::sound"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::sound_entity"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::spawn_info"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::start_configuration"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::stop_sound"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::store_cookie"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::swing_animation"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::system_chat"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::tab_list"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::tag_query"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::take_item_entity"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::teleport_entity"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::test_instance_block_status"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::ticking_state"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::ticking_step"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::transfer"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::update_advancements"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::update_attributes"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::update_mob_effect"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::update_recipes"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::update_tags"},
    schema_source_entry{"schema/protocol/777/play_clientbound.rsc", "refrain::protocol::v777::play::clientbound::waypoint"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::accept_teleportation"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::attack"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::block_entity_tag_query"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::bundle_item_selected"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::change_difficulty"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::change_game_mode"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::chat"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::chat_ack"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::chat_command"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::chat_command_signed"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::chat_session_update"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::chunk_batch_received"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::client_command"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::client_information"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::client_tick_end"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::command_suggestion"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::configuration_acknowledged"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::container_button_click"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::container_click"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::container_close"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::container_slot_state_changed"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::cookie_response"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::custom_click_action"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::custom_payload"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::debug_subscription_request"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::edit_book"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::entity_tag_query"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::interact"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::jigsaw_generate"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::keep_alive"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::lock_difficulty"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::move_player_pos"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::move_player_pos_rot"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::move_player_rot"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::move_player_status_only"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::move_vehicle"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::paddle_boat"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::pick_item_from_block"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::pick_item_from_entity"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::ping_request"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::place_recipe"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::player_abilities"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::player_action"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::player_command"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::player_input"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::player_loaded"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::pong"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::punch"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::recipe_book_change_settings"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::recipe_book_seen_recipe"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::rename_item"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::resource_pack"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::seen_advancements"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::select_trade"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::set_beacon"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::set_carried_item"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::set_command_block"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::set_command_minecart"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::set_creative_mode_slot"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::set_game_rule"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::set_jigsaw_block"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::set_structure_block"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::set_test_block"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::sign_update"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::spectator_action"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::teleport_to_entity"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::test_instance_block_action"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::use_item"},
    schema_source_entry{"schema/protocol/777/play_serverbound.rsc", "refrain::protocol::v777::play::serverbound::use_item_on"},
    schema_source_entry{"schema/protocol/777/status_clientbound.rsc", "refrain::protocol::v777::status::clientbound::pong_response"},
    schema_source_entry{"schema/protocol/777/status_clientbound.rsc", "refrain::protocol::v777::status::clientbound::status_response"},
    schema_source_entry{"schema/protocol/777/status_serverbound.rsc", "refrain::protocol::v777::status::serverbound::ping_request"},
    schema_source_entry{"schema/protocol/777/status_serverbound.rsc", "refrain::protocol::v777::status::serverbound::status_request"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_added"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_advancement_holder"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_argument_signatures"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_at_entity_payload"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_attribute_snapshot"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_block_entities_data"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_body"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_book_settings"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_bound"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_chat_type"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_chat_type_decoration"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_chunk_biome_data"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_clientbound_level_chunk_packet_data"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_common_player_spawn_info"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_data"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_data_3"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_entries_entry"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_entry"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_entry_2"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_entry_3"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_entry_4"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_explosion_particle_info"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_get_values"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_global_pos"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_lerp_steps"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_light_data"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_map_decoration"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_message_signature"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_network_payload"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_optional_payload"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_packed"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_packed_registry_entry"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_position_and_rotation"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_position_move_rotation"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_recipe_display_id"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_sound_event"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_swing_animation"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_type_settings"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_untrusted_entry"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_update"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_vec3"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_vec3i"},
    schema_source_entry{"schema/protocol/777/wire.rsc", "refrain::protocol::v777::wire::wire_weighted_entry"},
    schema_source_entry{"schema/server/config.rsc", "refrain::server::config::broadcast_options"},
    schema_source_entry{"schema/server/config.rsc", "refrain::server::config::host"},
    schema_source_entry{"schema/server/config.rsc", "refrain::server::config::install_options"},
    schema_source_entry{"schema/server/config.rsc", "refrain::server::config::key_rotation"},
    schema_source_entry{"schema/server/config.rsc", "refrain::server::config::legacy_admin"},
    schema_source_entry{"schema/server/config.rsc", "refrain::server::config::lifecycle_options"},
    schema_source_entry{"schema/server/config.rsc", "refrain::server::config::log_options"},
    schema_source_entry{"schema/server/config.rsc", "refrain::server::config::mods"},
    schema_source_entry{"schema/server/config.rsc", "refrain::server::config::mods_admin"},
    schema_source_entry{"schema/server/config.rsc", "refrain::server::config::network"},
    schema_source_entry{"schema/server/config.rsc", "refrain::server::config::operator_list"},
    schema_source_entry{"schema/server/config.rsc", "refrain::server::config::operator_rules"},
    schema_source_entry{"schema/server/config.rsc", "refrain::server::config::permission_defaults"},
    schema_source_entry{"schema/server/config.rsc", "refrain::server::config::permissions"},
    schema_source_entry{"schema/server/config.rsc", "refrain::server::config::runtime"},
    schema_source_entry{"schema/server/config.rsc", "refrain::server::config::signature_options"},
    schema_source_entry{"schema/server/config.rsc", "refrain::server::config::status_options"},
    schema_source_entry{"schema/server/config.rsc", "refrain::server::config::storage"},
    schema_source_entry{"schema/server/config.rsc", "refrain::server::config::stream_options"},
    schema_source_entry{"schema/server/config.rsc", "refrain::server::config::world"},
    schema_source_entry{"schema/server/submods.rsc", "refrain::server::submods::broadcast_config"},
    schema_source_entry{"schema/server/submods.rsc", "refrain::server::submods::chunks_config"},
    schema_source_entry{"schema/server/submods.rsc", "refrain::server::submods::commands_config"},
    schema_source_entry{"schema/server/submods.rsc", "refrain::server::submods::console_config"},
    schema_source_entry{"schema/server/submods.rsc", "refrain::server::submods::session_config"},
    schema_source_entry{"schema/server/submods.rsc", "refrain::server::submods::status_config"},
    schema_source_entry{"schema/server/submods.rsc", "refrain::server::submods::tab_config"},
    schema_source_entry{"schema/storage/chunk.rsc", "refrain::storage::block_pos"},
    schema_source_entry{"schema/storage/chunk.rsc", "refrain::storage::chunk"},
    schema_source_entry{"schema/storage/chunk.rsc", "refrain::storage::chunk_status"},
    schema_source_entry{"schema/storage/chunk.rsc", "refrain::storage::entity_record"},
    schema_source_entry{"schema/storage/chunk.rsc", "refrain::storage::heightmap_record"},
    schema_source_entry{"schema/storage/chunk.rsc", "refrain::storage::light_section"},
    schema_source_entry{"schema/storage/chunk.rsc", "refrain::storage::palette_entry"},
    schema_source_entry{"schema/storage/chunk.rsc", "refrain::storage::saved_tick"},
    schema_source_entry{"schema/storage/chunk.rsc", "refrain::storage::section_kind"},
    schema_source_entry{"schema/storage/chunk.rsc", "refrain::storage::section_record"},
};

inline constexpr std::array<event_entry, 13> events{
    event_entry{"refrain:event/refrain/services/hooks/permission_check", "refrain::services::hooks", 0xfc1e44f64051b615ULL, 1, "decide", false, false, 48, "1.0.0"},
    event_entry{"refrain:event/refrain/services/hooks/packet_filter", "refrain::services::hooks", 0x9a3b19e30d72a7b0ULL, 1, "decide", false, false, 24, "1.0.0"},
    event_entry{"refrain:event/refrain/services/hooks/command_intercept", "refrain::services::hooks", 0xd35603b2f653e8b3ULL, 2, "around", false, false, 48, "1.0.0"},
    event_entry{"refrain:event/refrain/services/hooks/movement_transform", "refrain::services::hooks", 0xcdf3062e81cb5987ULL, 3, "pipeline", false, false, 48, "1.0.0"},
    event_entry{"refrain:event/refrain/services/hooks/teleport_transform", "refrain::services::hooks", 0x6d0cdfbe536a5d91ULL, 3, "pipeline", false, false, 80, "1.0.0"},
    event_entry{"refrain:event/refrain/services/net_session/menu_opened", "refrain::services::net_session", 0xa91d4a6475644df2ULL, 0, "emit", false, false, 24, "1.0.0"},
    event_entry{"refrain:event/refrain/services/net_session/menu_closed", "refrain::services::net_session", 0x4c199e0f991d9763ULL, 0, "emit", false, false, 16, "1.0.0"},
    event_entry{"refrain:event/refrain/services/net_session/menu_slot_changed", "refrain::services::net_session", 0x7821eb4a3cf00260ULL, 0, "emit", false, false, 32, "1.0.0"},
    event_entry{"refrain:event/refrain/services/net_session/menu_clicked", "refrain::services::net_session", 0x2e6c36a831df39a8ULL, 0, "emit", false, false, 64, "1.0.0"},
    event_entry{"refrain:event/refrain/services/sim/tick_event", "refrain::services::sim", 0x66bfb309ee05273aULL, 0, "emit", false, false, 8, "1.0.0"},
    event_entry{"refrain:event/refrain/services/sim/block_changed", "refrain::services::sim", 0xd6414cf41965c306ULL, 0, "emit", false, false, 20, "1.0.0"},
    event_entry{"refrain:event/refrain/services/sim/entity_spawned", "refrain::services::sim", 0x001789c64fa4b85aULL, 0, "emit", false, false, 48, "1.0.0"},
    event_entry{"refrain:event/refrain/services/sim/entity_removed", "refrain::services::sim", 0xa8d216d1efdcebd0ULL, 0, "emit", false, false, 8, "1.0.0"},
};

[[nodiscard]] inline constexpr auto event_by_type(std::uint64_t type) noexcept
    -> const event_entry * {
    for (const auto &entry : events) {
        if (entry.type == type) {
            return &entry;
        }
    }
    return nullptr;
}

[[nodiscard]] inline constexpr auto event_by_id(std::string_view id) noexcept
    -> const event_entry * {
    for (const auto &entry : events) {
        if (entry.id == id) {
            return &entry;
        }
    }
    return nullptr;
}

inline constexpr std::array<contract_entry, 21> contracts{
    contract_entry{"refrain:host.core", 1, 3, 0, "05e2c291dc8de7e7", 16, "global", false},
    contract_entry{"refrain:host.kernel", 1, 2, 0, "05e2c291dc8de7e7", 8, "global", false},
    contract_entry{"refrain:host.metadata", 1, 1, 0, "05e2c291dc8de7e7", 8, "global", false},
    contract_entry{"refrain:host.platform", 1, 1, 0, "05e2c291dc8de7e7", 12, "global", false},
    contract_entry{"refrain:data.packs", 1, 0, 0, "05e2c291dc8de7e7", 4, "global", true},
    contract_entry{"refrain:mod.loader", 1, 3, 0, "05e2c291dc8de7e7", 5, "instanced", true},
    contract_entry{"refrain:net.protocol", 2, 2, 0, "05e2c291dc8de7e7", 14, "instanced", true},
    contract_entry{"refrain:net.session", 1, 1, 0, "05e2c291dc8de7e7", 6, "global", true},
    contract_entry{"refrain:net.translator", 1, 0, 0, "05e2c291dc8de7e7", 2, "global", true},
    contract_entry{"refrain:permissions", 1, 0, 0, "05e2c291dc8de7e7", 5, "global", true},
    contract_entry{"refrain:runtime", 2, 1, 0, "05e2c291dc8de7e7", 1, "global", true},
    contract_entry{"refrain:script.host", 1, 2, 0, "05e2c291dc8de7e7", 1, "global", false},
    contract_entry{"refrain:session.lifecycle", 1, 1, 0, "05e2c291dc8de7e7", 3, "instanced", true},
    contract_entry{"refrain:session.status", 1, 1, 0, "05e2c291dc8de7e7", 1, "instanced", true},
    contract_entry{"refrain:session.tab", 1, 1, 0, "05e2c291dc8de7e7", 1, "instanced", true},
    contract_entry{"refrain:sim", 1, 4, 0, "05e2c291dc8de7e7", 49, "global", true},
    contract_entry{"refrain:storage", 2, 0, 0, "05e2c291dc8de7e7", 9, "global", true},
    contract_entry{"refrain:transport", 1, 2, 0, "05e2c291dc8de7e7", 9, "instanced", true},
    contract_entry{"refrain:world", 1, 6, 0, "05e2c291dc8de7e7", 57, "per_world", true},
    contract_entry{"refrain:world.migration", 1, 0, 0, "05e2c291dc8de7e7", 3, "global", true},
    contract_entry{"refrain:worldgen", 1, 0, 0, "05e2c291dc8de7e7", 4, "global", true},
};

inline constexpr std::string_view schema_hash = "05e2c291dc8de7e7";

} // namespace refrain::metadata

#endif // REFRAIN_GENERATED_CPP_REFRAIN_METADATA_HPP
