// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
//
// GENERATED FILE - DO NOT EDIT.
// Source of truth: RSC/RIDL schemas (schema/, sdk/idl/).
// Regenerate with: refrain-tools schema gen
// Schema format: v1
// Schema hash: 05e2c291dc8de7e7

#ifndef REFRAIN_GENERATED_CPP_REFRAIN_REFLECTION_HPP
#define REFRAIN_GENERATED_CPP_REFRAIN_REFLECTION_HPP

#if defined(REFRAIN_USE_REFLECTION) && REFRAIN_USE_REFLECTION

// Optional reflection metadata over the generated C++ model: one
// custom_traits<T> specialization per generated struct/record (RSC
// + RIDL) with the qualified type name and the schema fields in
// declaration order. ABI-only members (`struct_size`, `reserved_N`
// padding) are not schema fields, so they are not reflected. With
// REFRAIN_USE_REFLECTION disabled this header is empty; normal
// consumers of the generated model never depend on refl-cpp.

#include <refrain/contracts.hpp>
#include <refrain/schema/protocol/777/common.hpp>
#include <refrain/schema/protocol/777/configuration_clientbound.hpp>
#include <refrain/schema/protocol/777/configuration_serverbound.hpp>
#include <refrain/schema/protocol/777/handshake_serverbound.hpp>
#include <refrain/schema/protocol/777/login_clientbound.hpp>
#include <refrain/schema/protocol/777/login_serverbound.hpp>
#include <refrain/schema/protocol/777/play_clientbound.hpp>
#include <refrain/schema/protocol/777/play_serverbound.hpp>
#include <refrain/schema/protocol/777/status_clientbound.hpp>
#include <refrain/schema/protocol/777/status_serverbound.hpp>
#include <refrain/schema/protocol/777/wire.hpp>
#include <refrain/schema/server/config.hpp>
#include <refrain/schema/server/submods.hpp>
#include <refrain/schema/storage/chunk.hpp>

#include <cstdint>
#include <string_view>
#include <tuple>

#include <refrain/reflect.hpp>

namespace refrain::reflect {

/// Extension metadata specialization point for generated RIDL
/// extensions. The primary template is empty; the generator
/// specializes it per declared extension.
template <typename T> struct custom_extension_traits {};

/// Generated RIDL struct 'refrain::core::chunk_pos'.
template <> struct custom_traits<::refrain::core::chunk_pos> {
    static constexpr std::string_view type_name = "refrain::core::chunk_pos";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"x", &::refrain::core::chunk_pos::x},
        refrain::reflect::custom_field{"z", &::refrain::core::chunk_pos::z});
};

/// Generated RIDL struct 'refrain::core::block_pos'.
template <> struct custom_traits<::refrain::core::block_pos> {
    static constexpr std::string_view type_name = "refrain::core::block_pos";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"x", &::refrain::core::block_pos::x},
        refrain::reflect::custom_field{"y", &::refrain::core::block_pos::y},
        refrain::reflect::custom_field{"z", &::refrain::core::block_pos::z});
};

/// Generated RIDL struct 'refrain::core::chunk_section_view'.
template <> struct custom_traits<::refrain::core::chunk_section_view> {
    static constexpr std::string_view type_name = "refrain::core::chunk_section_view";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"section_y", &::refrain::core::chunk_section_view::section_y},
        refrain::reflect::custom_field{"block_count", &::refrain::core::chunk_section_view::block_count},
        refrain::reflect::custom_field{"bits_per_entry", &::refrain::core::chunk_section_view::bits_per_entry},
        refrain::reflect::custom_field{"flags", &::refrain::core::chunk_section_view::flags},
        refrain::reflect::custom_field{"block_entities", &::refrain::core::chunk_section_view::block_entities});
};

/// Generated RIDL struct 'refrain::core::chunk_view'.
template <> struct custom_traits<::refrain::core::chunk_view> {
    static constexpr std::string_view type_name = "refrain::core::chunk_view";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"pos", &::refrain::core::chunk_view::pos},
        refrain::reflect::custom_field{"status", &::refrain::core::chunk_view::status},
        refrain::reflect::custom_field{"section_count", &::refrain::core::chunk_view::section_count},
        refrain::reflect::custom_field{"sections", &::refrain::core::chunk_view::sections});
};

/// Generated RIDL struct 'refrain::core::block_change'.
template <> struct custom_traits<::refrain::core::block_change> {
    static constexpr std::string_view type_name = "refrain::core::block_change";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"pos", &::refrain::core::block_change::pos},
        refrain::reflect::custom_field{"old_state", &::refrain::core::block_change::old_state},
        refrain::reflect::custom_field{"new_state", &::refrain::core::block_change::new_state});
};

/// Generated RIDL struct 'refrain::core::chunk_buffer'.
template <> struct custom_traits<::refrain::core::chunk_buffer> {
    static constexpr std::string_view type_name = "refrain::core::chunk_buffer";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"pos", &::refrain::core::chunk_buffer::pos},
        refrain::reflect::custom_field{"generation", &::refrain::core::chunk_buffer::generation},
        refrain::reflect::custom_field{"word_count", &::refrain::core::chunk_buffer::word_count},
        refrain::reflect::custom_field{"data", &::refrain::core::chunk_buffer::data});
};

/// Generated RIDL struct 'refrain::host::core::host_version'.
template <> struct custom_traits<::refrain::host::core::host_version> {
    static constexpr std::string_view type_name = "refrain::host::core::host_version";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"major", &::refrain::host::core::host_version::major},
        refrain::reflect::custom_field{"minor", &::refrain::host::core::host_version::minor},
        refrain::reflect::custom_field{"patch", &::refrain::host::core::host_version::patch});
};

/// Generated RIDL struct 'refrain::host::core::provider_ref'.
template <> struct custom_traits<::refrain::host::core::provider_ref> {
    static constexpr std::string_view type_name = "refrain::host::core::provider_ref";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"vtable", &::refrain::host::core::provider_ref::vtable},
        refrain::reflect::custom_field{"self", &::refrain::host::core::provider_ref::self},
        refrain::reflect::custom_field{"abi_major", &::refrain::host::core::provider_ref::abi_major},
        refrain::reflect::custom_field{"reserved", &::refrain::host::core::provider_ref::reserved});
};

/// Generated RIDL struct 'refrain::host::core::provider_handle'.
template <> struct custom_traits<::refrain::host::core::provider_handle> {
    static constexpr std::string_view type_name = "refrain::host::core::provider_handle";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"provider", &::refrain::host::core::provider_handle::provider},
        refrain::reflect::custom_field{"generation", &::refrain::host::core::provider_handle::generation},
        refrain::reflect::custom_field{"epoch", &::refrain::host::core::provider_handle::epoch});
};

/// Generated RIDL struct 'refrain::host::metadata::type_info'.
template <> struct custom_traits<::refrain::host::metadata::type_info> {
    static constexpr std::string_view type_name = "refrain::host::metadata::type_info";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::host::metadata::type_info::id},
        refrain::reflect::custom_field{"kind", &::refrain::host::metadata::type_info::kind},
        refrain::reflect::custom_field{"size", &::refrain::host::metadata::type_info::size},
        refrain::reflect::custom_field{"alignment", &::refrain::host::metadata::type_info::alignment},
        refrain::reflect::custom_field{"field_count", &::refrain::host::metadata::type_info::field_count},
        refrain::reflect::custom_field{"enum_count", &::refrain::host::metadata::type_info::enum_count});
};

/// Generated RIDL struct 'refrain::host::metadata::field_info'.
template <> struct custom_traits<::refrain::host::metadata::field_info> {
    static constexpr std::string_view type_name = "refrain::host::metadata::field_info";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"name", &::refrain::host::metadata::field_info::name},
        refrain::reflect::custom_field{"type_id", &::refrain::host::metadata::field_info::type_id},
        refrain::reflect::custom_field{"offset", &::refrain::host::metadata::field_info::offset},
        refrain::reflect::custom_field{"size", &::refrain::host::metadata::field_info::size},
        refrain::reflect::custom_field{"flags", &::refrain::host::metadata::field_info::flags});
};

/// Generated RIDL struct 'refrain::host::metadata::enum_value_info'.
template <> struct custom_traits<::refrain::host::metadata::enum_value_info> {
    static constexpr std::string_view type_name = "refrain::host::metadata::enum_value_info";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"name", &::refrain::host::metadata::enum_value_info::name},
        refrain::reflect::custom_field{"value", &::refrain::host::metadata::enum_value_info::value});
};

/// Generated RIDL struct 'refrain::host::metadata::contract_info'.
template <> struct custom_traits<::refrain::host::metadata::contract_info> {
    static constexpr std::string_view type_name = "refrain::host::metadata::contract_info";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::host::metadata::contract_info::id},
        refrain::reflect::custom_field{"abi_major", &::refrain::host::metadata::contract_info::abi_major},
        refrain::reflect::custom_field{"abi_minor", &::refrain::host::metadata::contract_info::abi_minor},
        refrain::reflect::custom_field{"abi_patch", &::refrain::host::metadata::contract_info::abi_patch},
        refrain::reflect::custom_field{"schema_hash", &::refrain::host::metadata::contract_info::schema_hash},
        refrain::reflect::custom_field{"method_count", &::refrain::host::metadata::contract_info::method_count});
};

/// Generated RSC struct 'refrain::protocol::v777::common::known_pack'.
template <> struct custom_traits<::refrain::protocol::v777::common::known_pack> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::common::known_pack";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"pack_namespace", &::refrain::protocol::v777::common::known_pack::pack_namespace},
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::common::known_pack::id},
        refrain::reflect::custom_field{"version", &::refrain::protocol::v777::common::known_pack::version});
};

/// Generated RSC struct 'refrain::protocol::v777::common::client_information_data'.
template <> struct custom_traits<::refrain::protocol::v777::common::client_information_data> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::common::client_information_data";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"language", &::refrain::protocol::v777::common::client_information_data::language},
        refrain::reflect::custom_field{"view_distance", &::refrain::protocol::v777::common::client_information_data::view_distance},
        refrain::reflect::custom_field{"visibility", &::refrain::protocol::v777::common::client_information_data::visibility},
        refrain::reflect::custom_field{"chat_colors", &::refrain::protocol::v777::common::client_information_data::chat_colors},
        refrain::reflect::custom_field{"model_customization", &::refrain::protocol::v777::common::client_information_data::model_customization},
        refrain::reflect::custom_field{"main_hand", &::refrain::protocol::v777::common::client_information_data::main_hand},
        refrain::reflect::custom_field{"text_filtering", &::refrain::protocol::v777::common::client_information_data::text_filtering},
        refrain::reflect::custom_field{"allows_listing", &::refrain::protocol::v777::common::client_information_data::allows_listing},
        refrain::reflect::custom_field{"particles", &::refrain::protocol::v777::common::client_information_data::particles});
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::clientbound::custom_payload'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::clientbound::custom_payload> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::clientbound::custom_payload";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"channel", &::refrain::protocol::v777::configuration::clientbound::custom_payload::channel},
        refrain::reflect::custom_field{"data", &::refrain::protocol::v777::configuration::clientbound::custom_payload::data});
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::clientbound::finish_configuration'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::clientbound::finish_configuration> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::clientbound::finish_configuration";
    static constexpr auto fields = std::make_tuple();
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::clientbound::keep_alive'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::clientbound::keep_alive> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::clientbound::keep_alive";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::configuration::clientbound::keep_alive::id});
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::clientbound::ping'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::clientbound::ping> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::clientbound::ping";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::configuration::clientbound::ping::id});
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::clientbound::update_enabled_features'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::clientbound::update_enabled_features> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::clientbound::update_enabled_features";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"features", &::refrain::protocol::v777::configuration::clientbound::update_enabled_features::features});
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::clientbound::select_known_packs'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::clientbound::select_known_packs> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::clientbound::select_known_packs";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"packs", &::refrain::protocol::v777::configuration::clientbound::select_known_packs::packs});
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::clientbound::cookie_request'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::clientbound::cookie_request> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::clientbound::cookie_request";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"key", &::refrain::protocol::v777::configuration::clientbound::cookie_request::key});
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::clientbound::disconnect'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::clientbound::disconnect> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::clientbound::disconnect";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"payload", &::refrain::protocol::v777::configuration::clientbound::disconnect::payload});
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::clientbound::reset_chat'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::clientbound::reset_chat> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::clientbound::reset_chat";
    static constexpr auto fields = std::make_tuple();
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::clientbound::registry_data'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::clientbound::registry_data> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::clientbound::registry_data";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"registry", &::refrain::protocol::v777::configuration::clientbound::registry_data::registry},
        refrain::reflect::custom_field{"entries", &::refrain::protocol::v777::configuration::clientbound::registry_data::entries});
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::clientbound::resource_pack_pop'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::clientbound::resource_pack_pop> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::clientbound::resource_pack_pop";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::configuration::clientbound::resource_pack_pop::id});
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::clientbound::resource_pack_push'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::clientbound::resource_pack_push> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::clientbound::resource_pack_push";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::configuration::clientbound::resource_pack_push::id},
        refrain::reflect::custom_field{"url", &::refrain::protocol::v777::configuration::clientbound::resource_pack_push::url},
        refrain::reflect::custom_field{"hash", &::refrain::protocol::v777::configuration::clientbound::resource_pack_push::hash},
        refrain::reflect::custom_field{"required", &::refrain::protocol::v777::configuration::clientbound::resource_pack_push::required},
        refrain::reflect::custom_field{"prompt", &::refrain::protocol::v777::configuration::clientbound::resource_pack_push::prompt});
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::clientbound::post_effects'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::clientbound::post_effects> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::clientbound::post_effects";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"post_effects", &::refrain::protocol::v777::configuration::clientbound::post_effects::post_effects});
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::clientbound::store_cookie'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::clientbound::store_cookie> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::clientbound::store_cookie";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"key", &::refrain::protocol::v777::configuration::clientbound::store_cookie::key},
        refrain::reflect::custom_field{"payload", &::refrain::protocol::v777::configuration::clientbound::store_cookie::payload});
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::clientbound::transfer'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::clientbound::transfer> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::clientbound::transfer";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"host", &::refrain::protocol::v777::configuration::clientbound::transfer::host},
        refrain::reflect::custom_field{"port", &::refrain::protocol::v777::configuration::clientbound::transfer::port});
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::clientbound::update_tags'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::clientbound::update_tags> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::clientbound::update_tags";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"tags", &::refrain::protocol::v777::configuration::clientbound::update_tags::tags});
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::clientbound::custom_report_details'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::clientbound::custom_report_details> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::clientbound::custom_report_details";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"details", &::refrain::protocol::v777::configuration::clientbound::custom_report_details::details});
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::clientbound::server_links'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::clientbound::server_links> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::clientbound::server_links";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"links", &::refrain::protocol::v777::configuration::clientbound::server_links::links});
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::clientbound::clear_dialog'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::clientbound::clear_dialog> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::clientbound::clear_dialog";
    static constexpr auto fields = std::make_tuple();
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::clientbound::show_dialog'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::clientbound::show_dialog> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::clientbound::show_dialog";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"dialog", &::refrain::protocol::v777::configuration::clientbound::show_dialog::dialog});
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::clientbound::code_of_conduct'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::clientbound::code_of_conduct> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::clientbound::code_of_conduct";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"code_of_conduct", &::refrain::protocol::v777::configuration::clientbound::code_of_conduct::code_of_conduct});
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::serverbound::client_information'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::serverbound::client_information> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::serverbound::client_information";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"information", &::refrain::protocol::v777::configuration::serverbound::client_information::information});
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::serverbound::cookie_response'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::serverbound::cookie_response> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::serverbound::cookie_response";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"key", &::refrain::protocol::v777::configuration::serverbound::cookie_response::key},
        refrain::reflect::custom_field{"payload", &::refrain::protocol::v777::configuration::serverbound::cookie_response::payload});
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::serverbound::custom_payload'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::serverbound::custom_payload> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::serverbound::custom_payload";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"channel", &::refrain::protocol::v777::configuration::serverbound::custom_payload::channel},
        refrain::reflect::custom_field{"data", &::refrain::protocol::v777::configuration::serverbound::custom_payload::data});
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::serverbound::finish_configuration'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::serverbound::finish_configuration> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::serverbound::finish_configuration";
    static constexpr auto fields = std::make_tuple();
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::serverbound::keep_alive'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::serverbound::keep_alive> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::serverbound::keep_alive";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::configuration::serverbound::keep_alive::id});
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::serverbound::pong'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::serverbound::pong> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::serverbound::pong";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::configuration::serverbound::pong::id});
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::serverbound::resource_pack'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::serverbound::resource_pack> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::serverbound::resource_pack";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::configuration::serverbound::resource_pack::id},
        refrain::reflect::custom_field{"action", &::refrain::protocol::v777::configuration::serverbound::resource_pack::action});
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::serverbound::select_known_packs'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::serverbound::select_known_packs> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::serverbound::select_known_packs";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"packs", &::refrain::protocol::v777::configuration::serverbound::select_known_packs::packs});
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::serverbound::accept_code_of_conduct'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::serverbound::accept_code_of_conduct> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::serverbound::accept_code_of_conduct";
    static constexpr auto fields = std::make_tuple();
};

/// Generated RSC packet 'refrain::protocol::v777::configuration::serverbound::custom_click_action'.
template <> struct custom_traits<::refrain::protocol::v777::configuration::serverbound::custom_click_action> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::configuration::serverbound::custom_click_action";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::configuration::serverbound::custom_click_action::id},
        refrain::reflect::custom_field{"payload", &::refrain::protocol::v777::configuration::serverbound::custom_click_action::payload});
};

/// Generated RSC packet 'refrain::protocol::v777::handshake::serverbound::intention'.
template <> struct custom_traits<::refrain::protocol::v777::handshake::serverbound::intention> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::handshake::serverbound::intention";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"protocol", &::refrain::protocol::v777::handshake::serverbound::intention::protocol},
        refrain::reflect::custom_field{"host", &::refrain::protocol::v777::handshake::serverbound::intention::host},
        refrain::reflect::custom_field{"port", &::refrain::protocol::v777::handshake::serverbound::intention::port},
        refrain::reflect::custom_field{"next", &::refrain::protocol::v777::handshake::serverbound::intention::next});
};

/// Generated RSC struct 'refrain::protocol::v777::login::clientbound::profile_property'.
template <> struct custom_traits<::refrain::protocol::v777::login::clientbound::profile_property> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::login::clientbound::profile_property";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"name", &::refrain::protocol::v777::login::clientbound::profile_property::name},
        refrain::reflect::custom_field{"value", &::refrain::protocol::v777::login::clientbound::profile_property::value},
        refrain::reflect::custom_field{"signature", &::refrain::protocol::v777::login::clientbound::profile_property::signature});
};

/// Generated RSC packet 'refrain::protocol::v777::login::clientbound::login_disconnect'.
template <> struct custom_traits<::refrain::protocol::v777::login::clientbound::login_disconnect> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::login::clientbound::login_disconnect";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"reason", &::refrain::protocol::v777::login::clientbound::login_disconnect::reason});
};

/// Generated RSC packet 'refrain::protocol::v777::login::clientbound::hello'.
template <> struct custom_traits<::refrain::protocol::v777::login::clientbound::hello> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::login::clientbound::hello";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"server_id", &::refrain::protocol::v777::login::clientbound::hello::server_id},
        refrain::reflect::custom_field{"public_key", &::refrain::protocol::v777::login::clientbound::hello::public_key},
        refrain::reflect::custom_field{"challenge", &::refrain::protocol::v777::login::clientbound::hello::challenge},
        refrain::reflect::custom_field{"should_authenticate", &::refrain::protocol::v777::login::clientbound::hello::should_authenticate});
};

/// Generated RSC packet 'refrain::protocol::v777::login::clientbound::login_finished'.
template <> struct custom_traits<::refrain::protocol::v777::login::clientbound::login_finished> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::login::clientbound::login_finished";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"profile_high", &::refrain::protocol::v777::login::clientbound::login_finished::profile_high},
        refrain::reflect::custom_field{"profile_low", &::refrain::protocol::v777::login::clientbound::login_finished::profile_low},
        refrain::reflect::custom_field{"name", &::refrain::protocol::v777::login::clientbound::login_finished::name},
        refrain::reflect::custom_field{"properties", &::refrain::protocol::v777::login::clientbound::login_finished::properties},
        refrain::reflect::custom_field{"session_high", &::refrain::protocol::v777::login::clientbound::login_finished::session_high},
        refrain::reflect::custom_field{"session_low", &::refrain::protocol::v777::login::clientbound::login_finished::session_low});
};

/// Generated RSC packet 'refrain::protocol::v777::login::clientbound::login_compression'.
template <> struct custom_traits<::refrain::protocol::v777::login::clientbound::login_compression> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::login::clientbound::login_compression";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"threshold", &::refrain::protocol::v777::login::clientbound::login_compression::threshold});
};

/// Generated RSC packet 'refrain::protocol::v777::login::clientbound::custom_query'.
template <> struct custom_traits<::refrain::protocol::v777::login::clientbound::custom_query> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::login::clientbound::custom_query";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"transaction_id", &::refrain::protocol::v777::login::clientbound::custom_query::transaction_id},
        refrain::reflect::custom_field{"channel", &::refrain::protocol::v777::login::clientbound::custom_query::channel},
        refrain::reflect::custom_field{"data", &::refrain::protocol::v777::login::clientbound::custom_query::data});
};

/// Generated RSC packet 'refrain::protocol::v777::login::clientbound::cookie_request'.
template <> struct custom_traits<::refrain::protocol::v777::login::clientbound::cookie_request> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::login::clientbound::cookie_request";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"key", &::refrain::protocol::v777::login::clientbound::cookie_request::key});
};

/// Generated RSC packet 'refrain::protocol::v777::login::serverbound::hello'.
template <> struct custom_traits<::refrain::protocol::v777::login::serverbound::hello> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::login::serverbound::hello";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"name", &::refrain::protocol::v777::login::serverbound::hello::name},
        refrain::reflect::custom_field{"profile_high", &::refrain::protocol::v777::login::serverbound::hello::profile_high},
        refrain::reflect::custom_field{"profile_low", &::refrain::protocol::v777::login::serverbound::hello::profile_low});
};

/// Generated RSC packet 'refrain::protocol::v777::login::serverbound::key'.
template <> struct custom_traits<::refrain::protocol::v777::login::serverbound::key> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::login::serverbound::key";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"keybytes", &::refrain::protocol::v777::login::serverbound::key::keybytes},
        refrain::reflect::custom_field{"encrypted_challenge", &::refrain::protocol::v777::login::serverbound::key::encrypted_challenge});
};

/// Generated RSC packet 'refrain::protocol::v777::login::serverbound::login_acknowledged'.
template <> struct custom_traits<::refrain::protocol::v777::login::serverbound::login_acknowledged> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::login::serverbound::login_acknowledged";
    static constexpr auto fields = std::make_tuple();
};

/// Generated RSC packet 'refrain::protocol::v777::login::serverbound::custom_query_answer'.
template <> struct custom_traits<::refrain::protocol::v777::login::serverbound::custom_query_answer> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::login::serverbound::custom_query_answer";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"transaction_id", &::refrain::protocol::v777::login::serverbound::custom_query_answer::transaction_id},
        refrain::reflect::custom_field{"has_payload", &::refrain::protocol::v777::login::serverbound::custom_query_answer::has_payload},
        refrain::reflect::custom_field{"data", &::refrain::protocol::v777::login::serverbound::custom_query_answer::data});
};

/// Generated RSC packet 'refrain::protocol::v777::login::serverbound::cookie_response'.
template <> struct custom_traits<::refrain::protocol::v777::login::serverbound::cookie_response> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::login::serverbound::cookie_response";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"key", &::refrain::protocol::v777::login::serverbound::cookie_response::key},
        refrain::reflect::custom_field{"payload", &::refrain::protocol::v777::login::serverbound::cookie_response::payload});
};

/// Generated RSC struct 'refrain::protocol::v777::play::clientbound::global_pos'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::global_pos> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::global_pos";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"dimension", &::refrain::protocol::v777::play::clientbound::global_pos::dimension},
        refrain::reflect::custom_field{"position", &::refrain::protocol::v777::play::clientbound::global_pos::position});
};

/// Generated RSC struct 'refrain::protocol::v777::play::clientbound::spawn_info'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::spawn_info> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::spawn_info";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"dimension_type", &::refrain::protocol::v777::play::clientbound::spawn_info::dimension_type},
        refrain::reflect::custom_field{"dimension", &::refrain::protocol::v777::play::clientbound::spawn_info::dimension},
        refrain::reflect::custom_field{"seed", &::refrain::protocol::v777::play::clientbound::spawn_info::seed},
        refrain::reflect::custom_field{"game_type", &::refrain::protocol::v777::play::clientbound::spawn_info::game_type},
        refrain::reflect::custom_field{"previous_game_type", &::refrain::protocol::v777::play::clientbound::spawn_info::previous_game_type},
        refrain::reflect::custom_field{"debug", &::refrain::protocol::v777::play::clientbound::spawn_info::debug},
        refrain::reflect::custom_field{"flat", &::refrain::protocol::v777::play::clientbound::spawn_info::flat},
        refrain::reflect::custom_field{"last_death_location", &::refrain::protocol::v777::play::clientbound::spawn_info::last_death_location},
        refrain::reflect::custom_field{"portal_cooldown", &::refrain::protocol::v777::play::clientbound::spawn_info::portal_cooldown},
        refrain::reflect::custom_field{"sea_level", &::refrain::protocol::v777::play::clientbound::spawn_info::sea_level});
};

/// Generated RSC struct 'refrain::protocol::v777::play::clientbound::clock_update'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::clock_update> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::clock_update";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"clock", &::refrain::protocol::v777::play::clientbound::clock_update::clock},
        refrain::reflect::custom_field{"total_ticks", &::refrain::protocol::v777::play::clientbound::clock_update::total_ticks},
        refrain::reflect::custom_field{"partial_tick", &::refrain::protocol::v777::play::clientbound::clock_update::partial_tick},
        refrain::reflect::custom_field{"rate", &::refrain::protocol::v777::play::clientbound::clock_update::rate});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::block_changed_ack'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::block_changed_ack> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::block_changed_ack";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"sequence", &::refrain::protocol::v777::play::clientbound::block_changed_ack::sequence});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::block_update'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::block_update> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::block_update";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"position", &::refrain::protocol::v777::play::clientbound::block_update::position},
        refrain::reflect::custom_field{"state", &::refrain::protocol::v777::play::clientbound::block_update::state});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::change_difficulty'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::change_difficulty> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::change_difficulty";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"difficulty", &::refrain::protocol::v777::play::clientbound::change_difficulty::difficulty},
        refrain::reflect::custom_field{"locked", &::refrain::protocol::v777::play::clientbound::change_difficulty::locked});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::chunk_batch_finished'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::chunk_batch_finished> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::chunk_batch_finished";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"batch_size", &::refrain::protocol::v777::play::clientbound::chunk_batch_finished::batch_size});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::chunk_batch_start'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::chunk_batch_start> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::chunk_batch_start";
    static constexpr auto fields = std::make_tuple();
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::entity_event'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::entity_event> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::entity_event";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"entity_id", &::refrain::protocol::v777::play::clientbound::entity_event::entity_id},
        refrain::reflect::custom_field{"event", &::refrain::protocol::v777::play::clientbound::entity_event::event});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::game_event'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::game_event> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::game_event";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"event", &::refrain::protocol::v777::play::clientbound::game_event::event},
        refrain::reflect::custom_field{"value", &::refrain::protocol::v777::play::clientbound::game_event::value});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::initialize_border'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::initialize_border> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::initialize_border";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"center_x", &::refrain::protocol::v777::play::clientbound::initialize_border::center_x},
        refrain::reflect::custom_field{"center_z", &::refrain::protocol::v777::play::clientbound::initialize_border::center_z},
        refrain::reflect::custom_field{"old_size", &::refrain::protocol::v777::play::clientbound::initialize_border::old_size},
        refrain::reflect::custom_field{"new_size", &::refrain::protocol::v777::play::clientbound::initialize_border::new_size},
        refrain::reflect::custom_field{"lerp_time", &::refrain::protocol::v777::play::clientbound::initialize_border::lerp_time},
        refrain::reflect::custom_field{"absolute_max_size", &::refrain::protocol::v777::play::clientbound::initialize_border::absolute_max_size},
        refrain::reflect::custom_field{"warning_blocks", &::refrain::protocol::v777::play::clientbound::initialize_border::warning_blocks},
        refrain::reflect::custom_field{"warning_time", &::refrain::protocol::v777::play::clientbound::initialize_border::warning_time});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::keep_alive'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::keep_alive> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::keep_alive";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::play::clientbound::keep_alive::id});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::login'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::login> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::login";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"player_id", &::refrain::protocol::v777::play::clientbound::login::player_id},
        refrain::reflect::custom_field{"hardcore", &::refrain::protocol::v777::play::clientbound::login::hardcore},
        refrain::reflect::custom_field{"levels", &::refrain::protocol::v777::play::clientbound::login::levels},
        refrain::reflect::custom_field{"max_players", &::refrain::protocol::v777::play::clientbound::login::max_players},
        refrain::reflect::custom_field{"chunk_radius", &::refrain::protocol::v777::play::clientbound::login::chunk_radius},
        refrain::reflect::custom_field{"simulation_distance", &::refrain::protocol::v777::play::clientbound::login::simulation_distance},
        refrain::reflect::custom_field{"reduced_debug_info", &::refrain::protocol::v777::play::clientbound::login::reduced_debug_info},
        refrain::reflect::custom_field{"show_death_screen", &::refrain::protocol::v777::play::clientbound::login::show_death_screen},
        refrain::reflect::custom_field{"limited_crafting", &::refrain::protocol::v777::play::clientbound::login::limited_crafting},
        refrain::reflect::custom_field{"spawn", &::refrain::protocol::v777::play::clientbound::login::spawn},
        refrain::reflect::custom_field{"online_mode", &::refrain::protocol::v777::play::clientbound::login::online_mode},
        refrain::reflect::custom_field{"enforces_secure_chat", &::refrain::protocol::v777::play::clientbound::login::enforces_secure_chat});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::player_abilities'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::player_abilities> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::player_abilities";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"flags", &::refrain::protocol::v777::play::clientbound::player_abilities::flags},
        refrain::reflect::custom_field{"flying_speed", &::refrain::protocol::v777::play::clientbound::player_abilities::flying_speed},
        refrain::reflect::custom_field{"walking_speed", &::refrain::protocol::v777::play::clientbound::player_abilities::walking_speed});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::player_position'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::player_position> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::player_position";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::play::clientbound::player_position::id},
        refrain::reflect::custom_field{"x", &::refrain::protocol::v777::play::clientbound::player_position::x},
        refrain::reflect::custom_field{"y", &::refrain::protocol::v777::play::clientbound::player_position::y},
        refrain::reflect::custom_field{"z", &::refrain::protocol::v777::play::clientbound::player_position::z},
        refrain::reflect::custom_field{"delta_x", &::refrain::protocol::v777::play::clientbound::player_position::delta_x},
        refrain::reflect::custom_field{"delta_y", &::refrain::protocol::v777::play::clientbound::player_position::delta_y},
        refrain::reflect::custom_field{"delta_z", &::refrain::protocol::v777::play::clientbound::player_position::delta_z},
        refrain::reflect::custom_field{"y_rot", &::refrain::protocol::v777::play::clientbound::player_position::y_rot},
        refrain::reflect::custom_field{"x_rot", &::refrain::protocol::v777::play::clientbound::player_position::x_rot},
        refrain::reflect::custom_field{"relatives", &::refrain::protocol::v777::play::clientbound::player_position::relatives});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_default_spawn_position'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_default_spawn_position> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_default_spawn_position";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"dimension", &::refrain::protocol::v777::play::clientbound::set_default_spawn_position::dimension},
        refrain::reflect::custom_field{"position", &::refrain::protocol::v777::play::clientbound::set_default_spawn_position::position},
        refrain::reflect::custom_field{"yaw", &::refrain::protocol::v777::play::clientbound::set_default_spawn_position::yaw},
        refrain::reflect::custom_field{"pitch", &::refrain::protocol::v777::play::clientbound::set_default_spawn_position::pitch});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_held_slot'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_held_slot> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_held_slot";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"slot", &::refrain::protocol::v777::play::clientbound::set_held_slot::slot});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_chunk_cache_center'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_chunk_cache_center> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_chunk_cache_center";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"chunk_x", &::refrain::protocol::v777::play::clientbound::set_chunk_cache_center::chunk_x},
        refrain::reflect::custom_field{"chunk_z", &::refrain::protocol::v777::play::clientbound::set_chunk_cache_center::chunk_z});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_chunk_cache_radius'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_chunk_cache_radius> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_chunk_cache_radius";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"radius", &::refrain::protocol::v777::play::clientbound::set_chunk_cache_radius::radius});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_time'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_time> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_time";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"game_time", &::refrain::protocol::v777::play::clientbound::set_time::game_time},
        refrain::reflect::custom_field{"clock_updates", &::refrain::protocol::v777::play::clientbound::set_time::clock_updates});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::bundle_delimiter'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::bundle_delimiter> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::bundle_delimiter";
    static constexpr auto fields = std::make_tuple();
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::add_entity'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::add_entity> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::add_entity";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::play::clientbound::add_entity::id},
        refrain::reflect::custom_field{"uuid", &::refrain::protocol::v777::play::clientbound::add_entity::uuid},
        refrain::reflect::custom_field{"type_", &::refrain::protocol::v777::play::clientbound::add_entity::type_},
        refrain::reflect::custom_field{"x", &::refrain::protocol::v777::play::clientbound::add_entity::x},
        refrain::reflect::custom_field{"y", &::refrain::protocol::v777::play::clientbound::add_entity::y},
        refrain::reflect::custom_field{"z", &::refrain::protocol::v777::play::clientbound::add_entity::z},
        refrain::reflect::custom_field{"movement", &::refrain::protocol::v777::play::clientbound::add_entity::movement},
        refrain::reflect::custom_field{"x_rot", &::refrain::protocol::v777::play::clientbound::add_entity::x_rot},
        refrain::reflect::custom_field{"y_rot", &::refrain::protocol::v777::play::clientbound::add_entity::y_rot},
        refrain::reflect::custom_field{"y_head_rot", &::refrain::protocol::v777::play::clientbound::add_entity::y_head_rot},
        refrain::reflect::custom_field{"data", &::refrain::protocol::v777::play::clientbound::add_entity::data});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::animate'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::animate> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::animate";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::play::clientbound::animate::id},
        refrain::reflect::custom_field{"action", &::refrain::protocol::v777::play::clientbound::animate::action});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::award_stats'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::award_stats> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::award_stats";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"payload", &::refrain::protocol::v777::play::clientbound::award_stats::payload});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::block_destruction'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::block_destruction> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::block_destruction";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::play::clientbound::block_destruction::id},
        refrain::reflect::custom_field{"pos", &::refrain::protocol::v777::play::clientbound::block_destruction::pos},
        refrain::reflect::custom_field{"progress", &::refrain::protocol::v777::play::clientbound::block_destruction::progress});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::block_entity_data'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::block_entity_data> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::block_entity_data";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"get_pos", &::refrain::protocol::v777::play::clientbound::block_entity_data::get_pos},
        refrain::reflect::custom_field{"get_type", &::refrain::protocol::v777::play::clientbound::block_entity_data::get_type},
        refrain::reflect::custom_field{"get_tag", &::refrain::protocol::v777::play::clientbound::block_entity_data::get_tag});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::block_event'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::block_event> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::block_event";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"pos", &::refrain::protocol::v777::play::clientbound::block_event::pos},
        refrain::reflect::custom_field{"b0", &::refrain::protocol::v777::play::clientbound::block_event::b0},
        refrain::reflect::custom_field{"b1", &::refrain::protocol::v777::play::clientbound::block_event::b1},
        refrain::reflect::custom_field{"block", &::refrain::protocol::v777::play::clientbound::block_event::block});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::boss_event'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::boss_event> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::boss_event";
    static constexpr auto fields = std::make_tuple();
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::chunks_biomes'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::chunks_biomes> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::chunks_biomes";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"chunk_biome_data", &::refrain::protocol::v777::play::clientbound::chunks_biomes::chunk_biome_data});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::clear_titles'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::clear_titles> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::clear_titles";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"reset_times", &::refrain::protocol::v777::play::clientbound::clear_titles::reset_times});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::command_suggestions'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::command_suggestions> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::command_suggestions";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::play::clientbound::command_suggestions::id},
        refrain::reflect::custom_field{"start", &::refrain::protocol::v777::play::clientbound::command_suggestions::start},
        refrain::reflect::custom_field{"length", &::refrain::protocol::v777::play::clientbound::command_suggestions::length},
        refrain::reflect::custom_field{"suggestions", &::refrain::protocol::v777::play::clientbound::command_suggestions::suggestions});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::commands'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::commands> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::commands";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"tree", &::refrain::protocol::v777::play::clientbound::commands::tree});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::container_close'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::container_close> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::container_close";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"container_id", &::refrain::protocol::v777::play::clientbound::container_close::container_id});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::container_set_content'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::container_set_content> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::container_set_content";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"container_id", &::refrain::protocol::v777::play::clientbound::container_set_content::container_id},
        refrain::reflect::custom_field{"state_id", &::refrain::protocol::v777::play::clientbound::container_set_content::state_id},
        refrain::reflect::custom_field{"items", &::refrain::protocol::v777::play::clientbound::container_set_content::items},
        refrain::reflect::custom_field{"carried_item", &::refrain::protocol::v777::play::clientbound::container_set_content::carried_item});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::container_set_data'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::container_set_data> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::container_set_data";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"container_id", &::refrain::protocol::v777::play::clientbound::container_set_data::container_id},
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::play::clientbound::container_set_data::id},
        refrain::reflect::custom_field{"value", &::refrain::protocol::v777::play::clientbound::container_set_data::value});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::container_set_slot'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::container_set_slot> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::container_set_slot";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"container_id", &::refrain::protocol::v777::play::clientbound::container_set_slot::container_id},
        refrain::reflect::custom_field{"state_id", &::refrain::protocol::v777::play::clientbound::container_set_slot::state_id},
        refrain::reflect::custom_field{"slot", &::refrain::protocol::v777::play::clientbound::container_set_slot::slot},
        refrain::reflect::custom_field{"item_stack", &::refrain::protocol::v777::play::clientbound::container_set_slot::item_stack});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::cookie_request'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::cookie_request> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::cookie_request";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"key", &::refrain::protocol::v777::play::clientbound::cookie_request::key});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::cooldown'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::cooldown> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::cooldown";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"cooldown_group", &::refrain::protocol::v777::play::clientbound::cooldown::cooldown_group},
        refrain::reflect::custom_field{"duration", &::refrain::protocol::v777::play::clientbound::cooldown::duration});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::custom_chat_completions'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::custom_chat_completions> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::custom_chat_completions";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"action", &::refrain::protocol::v777::play::clientbound::custom_chat_completions::action},
        refrain::reflect::custom_field{"entries", &::refrain::protocol::v777::play::clientbound::custom_chat_completions::entries});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::custom_payload'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::custom_payload> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::custom_payload";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"channel", &::refrain::protocol::v777::play::clientbound::custom_payload::channel},
        refrain::reflect::custom_field{"data", &::refrain::protocol::v777::play::clientbound::custom_payload::data});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::damage_event'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::damage_event> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::damage_event";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"entity_id", &::refrain::protocol::v777::play::clientbound::damage_event::entity_id},
        refrain::reflect::custom_field{"source_type", &::refrain::protocol::v777::play::clientbound::damage_event::source_type},
        refrain::reflect::custom_field{"field_2", &::refrain::protocol::v777::play::clientbound::damage_event::field_2},
        refrain::reflect::custom_field{"field_3", &::refrain::protocol::v777::play::clientbound::damage_event::field_3},
        refrain::reflect::custom_field{"source_position", &::refrain::protocol::v777::play::clientbound::damage_event::source_position});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::debug_block_value'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::debug_block_value> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::debug_block_value";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"block_pos", &::refrain::protocol::v777::play::clientbound::debug_block_value::block_pos},
        refrain::reflect::custom_field{"update", &::refrain::protocol::v777::play::clientbound::debug_block_value::update});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::debug_chunk_value'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::debug_chunk_value> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::debug_chunk_value";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"chunk_pos", &::refrain::protocol::v777::play::clientbound::debug_chunk_value::chunk_pos},
        refrain::reflect::custom_field{"update", &::refrain::protocol::v777::play::clientbound::debug_chunk_value::update});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::debug_entity_value'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::debug_entity_value> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::debug_entity_value";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"entity_id", &::refrain::protocol::v777::play::clientbound::debug_entity_value::entity_id},
        refrain::reflect::custom_field{"update", &::refrain::protocol::v777::play::clientbound::debug_entity_value::update});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::debug_event'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::debug_event> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::debug_event";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"event_", &::refrain::protocol::v777::play::clientbound::debug_event::event_});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::debug_sample'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::debug_sample> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::debug_sample";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"sample", &::refrain::protocol::v777::play::clientbound::debug_sample::sample},
        refrain::reflect::custom_field{"debug_sample_type", &::refrain::protocol::v777::play::clientbound::debug_sample::debug_sample_type});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::delete_chat'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::delete_chat> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::delete_chat";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"message_signature", &::refrain::protocol::v777::play::clientbound::delete_chat::message_signature});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::disconnect'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::disconnect> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::disconnect";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"payload", &::refrain::protocol::v777::play::clientbound::disconnect::payload});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::disguised_chat'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::disguised_chat> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::disguised_chat";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"message", &::refrain::protocol::v777::play::clientbound::disguised_chat::message},
        refrain::reflect::custom_field{"chat_type", &::refrain::protocol::v777::play::clientbound::disguised_chat::chat_type});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::entity_position_sync'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::entity_position_sync> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::entity_position_sync";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::play::clientbound::entity_position_sync::id},
        refrain::reflect::custom_field{"position", &::refrain::protocol::v777::play::clientbound::entity_position_sync::position},
        refrain::reflect::custom_field{"y_rot", &::refrain::protocol::v777::play::clientbound::entity_position_sync::y_rot},
        refrain::reflect::custom_field{"x_rot", &::refrain::protocol::v777::play::clientbound::entity_position_sync::x_rot},
        refrain::reflect::custom_field{"on_ground", &::refrain::protocol::v777::play::clientbound::entity_position_sync::on_ground});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::explode'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::explode> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::explode";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"center", &::refrain::protocol::v777::play::clientbound::explode::center},
        refrain::reflect::custom_field{"radius", &::refrain::protocol::v777::play::clientbound::explode::radius},
        refrain::reflect::custom_field{"block_count", &::refrain::protocol::v777::play::clientbound::explode::block_count},
        refrain::reflect::custom_field{"player_knockback", &::refrain::protocol::v777::play::clientbound::explode::player_knockback},
        refrain::reflect::custom_field{"explosion_particle", &::refrain::protocol::v777::play::clientbound::explode::explosion_particle},
        refrain::reflect::custom_field{"explosion_sound", &::refrain::protocol::v777::play::clientbound::explode::explosion_sound},
        refrain::reflect::custom_field{"block_particles", &::refrain::protocol::v777::play::clientbound::explode::block_particles},
        refrain::reflect::custom_field{"play_sound", &::refrain::protocol::v777::play::clientbound::explode::play_sound});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::add_transient_block'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::add_transient_block> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::add_transient_block";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"pos", &::refrain::protocol::v777::play::clientbound::add_transient_block::pos},
        refrain::reflect::custom_field{"block_state", &::refrain::protocol::v777::play::clientbound::add_transient_block::block_state});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::forget_level_chunk'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::forget_level_chunk> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::forget_level_chunk";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"pos", &::refrain::protocol::v777::play::clientbound::forget_level_chunk::pos});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::game_rule_values'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::game_rule_values> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::game_rule_values";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"payload", &::refrain::protocol::v777::play::clientbound::game_rule_values::payload});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::game_test_highlight_pos'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::game_test_highlight_pos> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::game_test_highlight_pos";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"absolute_pos", &::refrain::protocol::v777::play::clientbound::game_test_highlight_pos::absolute_pos},
        refrain::reflect::custom_field{"relative_pos", &::refrain::protocol::v777::play::clientbound::game_test_highlight_pos::relative_pos});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::mount_screen_open'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::mount_screen_open> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::mount_screen_open";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"container_id", &::refrain::protocol::v777::play::clientbound::mount_screen_open::container_id},
        refrain::reflect::custom_field{"inventory_columns", &::refrain::protocol::v777::play::clientbound::mount_screen_open::inventory_columns},
        refrain::reflect::custom_field{"entity_id", &::refrain::protocol::v777::play::clientbound::mount_screen_open::entity_id});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::hurt_animation'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::hurt_animation> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::hurt_animation";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::play::clientbound::hurt_animation::id},
        refrain::reflect::custom_field{"yaw", &::refrain::protocol::v777::play::clientbound::hurt_animation::yaw});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::level_chunk_with_light'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::level_chunk_with_light> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::level_chunk_with_light";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"x", &::refrain::protocol::v777::play::clientbound::level_chunk_with_light::x},
        refrain::reflect::custom_field{"z", &::refrain::protocol::v777::play::clientbound::level_chunk_with_light::z},
        refrain::reflect::custom_field{"chunk_data", &::refrain::protocol::v777::play::clientbound::level_chunk_with_light::chunk_data},
        refrain::reflect::custom_field{"light_data", &::refrain::protocol::v777::play::clientbound::level_chunk_with_light::light_data});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::level_event'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::level_event> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::level_event";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"type_", &::refrain::protocol::v777::play::clientbound::level_event::type_},
        refrain::reflect::custom_field{"pos", &::refrain::protocol::v777::play::clientbound::level_event::pos},
        refrain::reflect::custom_field{"data", &::refrain::protocol::v777::play::clientbound::level_event::data},
        refrain::reflect::custom_field{"global_event", &::refrain::protocol::v777::play::clientbound::level_event::global_event});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::level_particles'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::level_particles> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::level_particles";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"particle", &::refrain::protocol::v777::play::clientbound::level_particles::particle},
        refrain::reflect::custom_field{"override_limiter", &::refrain::protocol::v777::play::clientbound::level_particles::override_limiter},
        refrain::reflect::custom_field{"always_show", &::refrain::protocol::v777::play::clientbound::level_particles::always_show},
        refrain::reflect::custom_field{"x", &::refrain::protocol::v777::play::clientbound::level_particles::x},
        refrain::reflect::custom_field{"y", &::refrain::protocol::v777::play::clientbound::level_particles::y},
        refrain::reflect::custom_field{"z", &::refrain::protocol::v777::play::clientbound::level_particles::z},
        refrain::reflect::custom_field{"x_dist", &::refrain::protocol::v777::play::clientbound::level_particles::x_dist},
        refrain::reflect::custom_field{"y_dist", &::refrain::protocol::v777::play::clientbound::level_particles::y_dist},
        refrain::reflect::custom_field{"z_dist", &::refrain::protocol::v777::play::clientbound::level_particles::z_dist},
        refrain::reflect::custom_field{"x_max_speed", &::refrain::protocol::v777::play::clientbound::level_particles::x_max_speed},
        refrain::reflect::custom_field{"y_max_speed", &::refrain::protocol::v777::play::clientbound::level_particles::y_max_speed},
        refrain::reflect::custom_field{"z_max_speed", &::refrain::protocol::v777::play::clientbound::level_particles::z_max_speed},
        refrain::reflect::custom_field{"count", &::refrain::protocol::v777::play::clientbound::level_particles::count},
        refrain::reflect::custom_field{"randomization_type", &::refrain::protocol::v777::play::clientbound::level_particles::randomization_type});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::light_update'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::light_update> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::light_update";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"x", &::refrain::protocol::v777::play::clientbound::light_update::x},
        refrain::reflect::custom_field{"z", &::refrain::protocol::v777::play::clientbound::light_update::z},
        refrain::reflect::custom_field{"light_data", &::refrain::protocol::v777::play::clientbound::light_update::light_data});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::low_disk_space_warning'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::low_disk_space_warning> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::low_disk_space_warning";
    static constexpr auto fields = std::make_tuple();
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::map_item_data'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::map_item_data> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::map_item_data";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"map_id", &::refrain::protocol::v777::play::clientbound::map_item_data::map_id},
        refrain::reflect::custom_field{"scale", &::refrain::protocol::v777::play::clientbound::map_item_data::scale},
        refrain::reflect::custom_field{"locked", &::refrain::protocol::v777::play::clientbound::map_item_data::locked},
        refrain::reflect::custom_field{"decorations", &::refrain::protocol::v777::play::clientbound::map_item_data::decorations},
        refrain::reflect::custom_field{"color_patch", &::refrain::protocol::v777::play::clientbound::map_item_data::color_patch});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::merchant_offers'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::merchant_offers> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::merchant_offers";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"container_id", &::refrain::protocol::v777::play::clientbound::merchant_offers::container_id},
        refrain::reflect::custom_field{"offers", &::refrain::protocol::v777::play::clientbound::merchant_offers::offers},
        refrain::reflect::custom_field{"villager_level", &::refrain::protocol::v777::play::clientbound::merchant_offers::villager_level},
        refrain::reflect::custom_field{"villager_xp", &::refrain::protocol::v777::play::clientbound::merchant_offers::villager_xp},
        refrain::reflect::custom_field{"show_progress", &::refrain::protocol::v777::play::clientbound::merchant_offers::show_progress},
        refrain::reflect::custom_field{"can_restock", &::refrain::protocol::v777::play::clientbound::merchant_offers::can_restock});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::move_entity_pos'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::move_entity_pos> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::move_entity_pos";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"entity_id", &::refrain::protocol::v777::play::clientbound::move_entity_pos::entity_id},
        refrain::reflect::custom_field{"delta", &::refrain::protocol::v777::play::clientbound::move_entity_pos::delta});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::move_entity_pos_rot'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::move_entity_pos_rot> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::move_entity_pos_rot";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"entity_id", &::refrain::protocol::v777::play::clientbound::move_entity_pos_rot::entity_id},
        refrain::reflect::custom_field{"delta", &::refrain::protocol::v777::play::clientbound::move_entity_pos_rot::delta},
        refrain::reflect::custom_field{"y_rot", &::refrain::protocol::v777::play::clientbound::move_entity_pos_rot::y_rot},
        refrain::reflect::custom_field{"x_rot", &::refrain::protocol::v777::play::clientbound::move_entity_pos_rot::x_rot});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::move_minecart_along_track'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::move_minecart_along_track> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::move_minecart_along_track";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"entity_id", &::refrain::protocol::v777::play::clientbound::move_minecart_along_track::entity_id},
        refrain::reflect::custom_field{"lerp_steps", &::refrain::protocol::v777::play::clientbound::move_minecart_along_track::lerp_steps});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::move_entity_rot'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::move_entity_rot> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::move_entity_rot";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"entity_id", &::refrain::protocol::v777::play::clientbound::move_entity_rot::entity_id},
        refrain::reflect::custom_field{"on_ground", &::refrain::protocol::v777::play::clientbound::move_entity_rot::on_ground},
        refrain::reflect::custom_field{"y_rot", &::refrain::protocol::v777::play::clientbound::move_entity_rot::y_rot},
        refrain::reflect::custom_field{"x_rot", &::refrain::protocol::v777::play::clientbound::move_entity_rot::x_rot});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::move_vehicle'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::move_vehicle> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::move_vehicle";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"payload", &::refrain::protocol::v777::play::clientbound::move_vehicle::payload});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::open_book'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::open_book> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::open_book";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"hand", &::refrain::protocol::v777::play::clientbound::open_book::hand});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::open_screen'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::open_screen> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::open_screen";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"get_container_id", &::refrain::protocol::v777::play::clientbound::open_screen::get_container_id},
        refrain::reflect::custom_field{"get_type", &::refrain::protocol::v777::play::clientbound::open_screen::get_type},
        refrain::reflect::custom_field{"get_title", &::refrain::protocol::v777::play::clientbound::open_screen::get_title});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::open_sign_editor'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::open_sign_editor> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::open_sign_editor";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"pos", &::refrain::protocol::v777::play::clientbound::open_sign_editor::pos},
        refrain::reflect::custom_field{"slot", &::refrain::protocol::v777::play::clientbound::open_sign_editor::slot});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::ping'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::ping> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::ping";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::play::clientbound::ping::id});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::pong_response'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::pong_response> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::pong_response";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"time", &::refrain::protocol::v777::play::clientbound::pong_response::time});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::place_ghost_recipe'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::place_ghost_recipe> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::place_ghost_recipe";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"container_id", &::refrain::protocol::v777::play::clientbound::place_ghost_recipe::container_id},
        refrain::reflect::custom_field{"recipe_display", &::refrain::protocol::v777::play::clientbound::place_ghost_recipe::recipe_display});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::player_chat'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::player_chat> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::player_chat";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"global_index", &::refrain::protocol::v777::play::clientbound::player_chat::global_index},
        refrain::reflect::custom_field{"sender", &::refrain::protocol::v777::play::clientbound::player_chat::sender},
        refrain::reflect::custom_field{"index", &::refrain::protocol::v777::play::clientbound::player_chat::index},
        refrain::reflect::custom_field{"signature", &::refrain::protocol::v777::play::clientbound::player_chat::signature},
        refrain::reflect::custom_field{"body", &::refrain::protocol::v777::play::clientbound::player_chat::body},
        refrain::reflect::custom_field{"unsigned_content", &::refrain::protocol::v777::play::clientbound::player_chat::unsigned_content},
        refrain::reflect::custom_field{"filter_mask", &::refrain::protocol::v777::play::clientbound::player_chat::filter_mask},
        refrain::reflect::custom_field{"chat_type", &::refrain::protocol::v777::play::clientbound::player_chat::chat_type});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::player_combat_end'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::player_combat_end> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::player_combat_end";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"duration", &::refrain::protocol::v777::play::clientbound::player_combat_end::duration});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::player_combat_enter'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::player_combat_enter> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::player_combat_enter";
    static constexpr auto fields = std::make_tuple();
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::player_combat_kill'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::player_combat_kill> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::player_combat_kill";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"player_id", &::refrain::protocol::v777::play::clientbound::player_combat_kill::player_id},
        refrain::reflect::custom_field{"message", &::refrain::protocol::v777::play::clientbound::player_combat_kill::message});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::player_info_remove'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::player_info_remove> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::player_info_remove";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"profile_ids", &::refrain::protocol::v777::play::clientbound::player_info_remove::profile_ids});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::player_info_update'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::player_info_update> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::player_info_update";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"payload", &::refrain::protocol::v777::play::clientbound::player_info_update::payload});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::player_look_at'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::player_look_at> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::player_look_at";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"from_anchor", &::refrain::protocol::v777::play::clientbound::player_look_at::from_anchor},
        refrain::reflect::custom_field{"x", &::refrain::protocol::v777::play::clientbound::player_look_at::x},
        refrain::reflect::custom_field{"y", &::refrain::protocol::v777::play::clientbound::player_look_at::y},
        refrain::reflect::custom_field{"z", &::refrain::protocol::v777::play::clientbound::player_look_at::z},
        refrain::reflect::custom_field{"at_entity", &::refrain::protocol::v777::play::clientbound::player_look_at::at_entity});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::player_rotation'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::player_rotation> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::player_rotation";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"y_rot", &::refrain::protocol::v777::play::clientbound::player_rotation::y_rot},
        refrain::reflect::custom_field{"relative_y", &::refrain::protocol::v777::play::clientbound::player_rotation::relative_y},
        refrain::reflect::custom_field{"x_rot", &::refrain::protocol::v777::play::clientbound::player_rotation::x_rot},
        refrain::reflect::custom_field{"relative_x", &::refrain::protocol::v777::play::clientbound::player_rotation::relative_x});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::recipe_book_add'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::recipe_book_add> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::recipe_book_add";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"entries", &::refrain::protocol::v777::play::clientbound::recipe_book_add::entries},
        refrain::reflect::custom_field{"replace", &::refrain::protocol::v777::play::clientbound::recipe_book_add::replace});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::recipe_book_remove'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::recipe_book_remove> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::recipe_book_remove";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"recipes", &::refrain::protocol::v777::play::clientbound::recipe_book_remove::recipes});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::recipe_book_settings'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::recipe_book_settings> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::recipe_book_settings";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"book_settings", &::refrain::protocol::v777::play::clientbound::recipe_book_settings::book_settings});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::remove_entities'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::remove_entities> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::remove_entities";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"entity_ids", &::refrain::protocol::v777::play::clientbound::remove_entities::entity_ids});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::remove_mob_effect'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::remove_mob_effect> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::remove_mob_effect";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"entity_id", &::refrain::protocol::v777::play::clientbound::remove_mob_effect::entity_id},
        refrain::reflect::custom_field{"effect", &::refrain::protocol::v777::play::clientbound::remove_mob_effect::effect});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::reset_score'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::reset_score> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::reset_score";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"owner", &::refrain::protocol::v777::play::clientbound::reset_score::owner},
        refrain::reflect::custom_field{"objective_name", &::refrain::protocol::v777::play::clientbound::reset_score::objective_name});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::resource_pack_pop'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::resource_pack_pop> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::resource_pack_pop";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::play::clientbound::resource_pack_pop::id});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::resource_pack_push'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::resource_pack_push> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::resource_pack_push";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::play::clientbound::resource_pack_push::id},
        refrain::reflect::custom_field{"url", &::refrain::protocol::v777::play::clientbound::resource_pack_push::url},
        refrain::reflect::custom_field{"hash", &::refrain::protocol::v777::play::clientbound::resource_pack_push::hash},
        refrain::reflect::custom_field{"required", &::refrain::protocol::v777::play::clientbound::resource_pack_push::required},
        refrain::reflect::custom_field{"prompt", &::refrain::protocol::v777::play::clientbound::resource_pack_push::prompt});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::post_effects'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::post_effects> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::post_effects";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"post_effects", &::refrain::protocol::v777::play::clientbound::post_effects::post_effects});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::respawn'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::respawn> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::respawn";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"common_player_spawn_info", &::refrain::protocol::v777::play::clientbound::respawn::common_player_spawn_info},
        refrain::reflect::custom_field{"data_to_keep", &::refrain::protocol::v777::play::clientbound::respawn::data_to_keep});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::rotate_head'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::rotate_head> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::rotate_head";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"entity_id", &::refrain::protocol::v777::play::clientbound::rotate_head::entity_id},
        refrain::reflect::custom_field{"y_head_rot", &::refrain::protocol::v777::play::clientbound::rotate_head::y_head_rot});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::section_blocks_update'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::section_blocks_update> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::section_blocks_update";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"section_pos", &::refrain::protocol::v777::play::clientbound::section_blocks_update::section_pos},
        refrain::reflect::custom_field{"positions", &::refrain::protocol::v777::play::clientbound::section_blocks_update::positions});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::select_advancements_tab'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::select_advancements_tab> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::select_advancements_tab";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"tab", &::refrain::protocol::v777::play::clientbound::select_advancements_tab::tab});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::server_data'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::server_data> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::server_data";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"motd", &::refrain::protocol::v777::play::clientbound::server_data::motd},
        refrain::reflect::custom_field{"icon_bytes", &::refrain::protocol::v777::play::clientbound::server_data::icon_bytes});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_action_bar_text'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_action_bar_text> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_action_bar_text";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"text", &::refrain::protocol::v777::play::clientbound::set_action_bar_text::text});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_border_center'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_border_center> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_border_center";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"new_center_x", &::refrain::protocol::v777::play::clientbound::set_border_center::new_center_x},
        refrain::reflect::custom_field{"new_center_z", &::refrain::protocol::v777::play::clientbound::set_border_center::new_center_z});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_border_lerp_size'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_border_lerp_size> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_border_lerp_size";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"old_size", &::refrain::protocol::v777::play::clientbound::set_border_lerp_size::old_size},
        refrain::reflect::custom_field{"new_size", &::refrain::protocol::v777::play::clientbound::set_border_lerp_size::new_size},
        refrain::reflect::custom_field{"lerp_time", &::refrain::protocol::v777::play::clientbound::set_border_lerp_size::lerp_time});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_border_size'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_border_size> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_border_size";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"size", &::refrain::protocol::v777::play::clientbound::set_border_size::size});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_border_warning_delay'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_border_warning_delay> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_border_warning_delay";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"warning_delay", &::refrain::protocol::v777::play::clientbound::set_border_warning_delay::warning_delay});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_border_warning_distance'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_border_warning_distance> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_border_warning_distance";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"warning_blocks", &::refrain::protocol::v777::play::clientbound::set_border_warning_distance::warning_blocks});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_camera'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_camera> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_camera";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"camera_id", &::refrain::protocol::v777::play::clientbound::set_camera::camera_id});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_cursor_item'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_cursor_item> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_cursor_item";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"contents", &::refrain::protocol::v777::play::clientbound::set_cursor_item::contents});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_display_objective'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_display_objective> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_display_objective";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"slot", &::refrain::protocol::v777::play::clientbound::set_display_objective::slot},
        refrain::reflect::custom_field{"objective_name", &::refrain::protocol::v777::play::clientbound::set_display_objective::objective_name});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_entity_data'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_entity_data> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_entity_data";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"entity_id", &::refrain::protocol::v777::play::clientbound::set_entity_data::entity_id},
        refrain::reflect::custom_field{"values", &::refrain::protocol::v777::play::clientbound::set_entity_data::values});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_entity_link'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_entity_link> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_entity_link";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"source_id", &::refrain::protocol::v777::play::clientbound::set_entity_link::source_id},
        refrain::reflect::custom_field{"dest_id", &::refrain::protocol::v777::play::clientbound::set_entity_link::dest_id});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_entity_motion'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_entity_motion> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_entity_motion";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::play::clientbound::set_entity_motion::id},
        refrain::reflect::custom_field{"movement", &::refrain::protocol::v777::play::clientbound::set_entity_motion::movement});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_equipment'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_equipment> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_equipment";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"entries", &::refrain::protocol::v777::play::clientbound::set_equipment::entries});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_experience'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_experience> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_experience";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"experience_progress", &::refrain::protocol::v777::play::clientbound::set_experience::experience_progress},
        refrain::reflect::custom_field{"experience_level", &::refrain::protocol::v777::play::clientbound::set_experience::experience_level},
        refrain::reflect::custom_field{"total_experience", &::refrain::protocol::v777::play::clientbound::set_experience::total_experience});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_health'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_health> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_health";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"health", &::refrain::protocol::v777::play::clientbound::set_health::health},
        refrain::reflect::custom_field{"food", &::refrain::protocol::v777::play::clientbound::set_health::food},
        refrain::reflect::custom_field{"saturation", &::refrain::protocol::v777::play::clientbound::set_health::saturation});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_objective'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_objective> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_objective";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"payload", &::refrain::protocol::v777::play::clientbound::set_objective::payload});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_passengers'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_passengers> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_passengers";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"vehicle", &::refrain::protocol::v777::play::clientbound::set_passengers::vehicle},
        refrain::reflect::custom_field{"passengers", &::refrain::protocol::v777::play::clientbound::set_passengers::passengers});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_player_inventory'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_player_inventory> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_player_inventory";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"slot", &::refrain::protocol::v777::play::clientbound::set_player_inventory::slot},
        refrain::reflect::custom_field{"contents", &::refrain::protocol::v777::play::clientbound::set_player_inventory::contents});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_player_team'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_player_team> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_player_team";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"payload", &::refrain::protocol::v777::play::clientbound::set_player_team::payload});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_score'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_score> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_score";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"owner", &::refrain::protocol::v777::play::clientbound::set_score::owner},
        refrain::reflect::custom_field{"objective_name", &::refrain::protocol::v777::play::clientbound::set_score::objective_name},
        refrain::reflect::custom_field{"score", &::refrain::protocol::v777::play::clientbound::set_score::score},
        refrain::reflect::custom_field{"display", &::refrain::protocol::v777::play::clientbound::set_score::display},
        refrain::reflect::custom_field{"number_format", &::refrain::protocol::v777::play::clientbound::set_score::number_format});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_simulation_distance'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_simulation_distance> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_simulation_distance";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"simulation_distance", &::refrain::protocol::v777::play::clientbound::set_simulation_distance::simulation_distance});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_subtitle_text'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_subtitle_text> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_subtitle_text";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"text", &::refrain::protocol::v777::play::clientbound::set_subtitle_text::text});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_title_text'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_title_text> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_title_text";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"text", &::refrain::protocol::v777::play::clientbound::set_title_text::text});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::set_titles_animation'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::set_titles_animation> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::set_titles_animation";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"fade_in", &::refrain::protocol::v777::play::clientbound::set_titles_animation::fade_in},
        refrain::reflect::custom_field{"stay", &::refrain::protocol::v777::play::clientbound::set_titles_animation::stay},
        refrain::reflect::custom_field{"fade_out", &::refrain::protocol::v777::play::clientbound::set_titles_animation::fade_out});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::sound_entity'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::sound_entity> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::sound_entity";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"sound", &::refrain::protocol::v777::play::clientbound::sound_entity::sound},
        refrain::reflect::custom_field{"source", &::refrain::protocol::v777::play::clientbound::sound_entity::source},
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::play::clientbound::sound_entity::id},
        refrain::reflect::custom_field{"volume", &::refrain::protocol::v777::play::clientbound::sound_entity::volume},
        refrain::reflect::custom_field{"pitch", &::refrain::protocol::v777::play::clientbound::sound_entity::pitch},
        refrain::reflect::custom_field{"seed", &::refrain::protocol::v777::play::clientbound::sound_entity::seed});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::sound'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::sound> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::sound";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"sound", &::refrain::protocol::v777::play::clientbound::sound::sound},
        refrain::reflect::custom_field{"source", &::refrain::protocol::v777::play::clientbound::sound::source},
        refrain::reflect::custom_field{"x", &::refrain::protocol::v777::play::clientbound::sound::x},
        refrain::reflect::custom_field{"y", &::refrain::protocol::v777::play::clientbound::sound::y},
        refrain::reflect::custom_field{"z", &::refrain::protocol::v777::play::clientbound::sound::z},
        refrain::reflect::custom_field{"volume", &::refrain::protocol::v777::play::clientbound::sound::volume},
        refrain::reflect::custom_field{"pitch", &::refrain::protocol::v777::play::clientbound::sound::pitch},
        refrain::reflect::custom_field{"seed", &::refrain::protocol::v777::play::clientbound::sound::seed});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::start_configuration'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::start_configuration> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::start_configuration";
    static constexpr auto fields = std::make_tuple();
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::stop_sound'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::stop_sound> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::stop_sound";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"payload", &::refrain::protocol::v777::play::clientbound::stop_sound::payload});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::store_cookie'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::store_cookie> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::store_cookie";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"key", &::refrain::protocol::v777::play::clientbound::store_cookie::key},
        refrain::reflect::custom_field{"payload", &::refrain::protocol::v777::play::clientbound::store_cookie::payload});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::swing_animation'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::swing_animation> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::swing_animation";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"entity_id", &::refrain::protocol::v777::play::clientbound::swing_animation::entity_id},
        refrain::reflect::custom_field{"hand", &::refrain::protocol::v777::play::clientbound::swing_animation::hand},
        refrain::reflect::custom_field{"animation", &::refrain::protocol::v777::play::clientbound::swing_animation::animation});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::system_chat'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::system_chat> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::system_chat";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"content", &::refrain::protocol::v777::play::clientbound::system_chat::content},
        refrain::reflect::custom_field{"overlay", &::refrain::protocol::v777::play::clientbound::system_chat::overlay});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::tab_list'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::tab_list> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::tab_list";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"header", &::refrain::protocol::v777::play::clientbound::tab_list::header},
        refrain::reflect::custom_field{"footer", &::refrain::protocol::v777::play::clientbound::tab_list::footer});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::tag_query'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::tag_query> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::tag_query";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"transaction_id", &::refrain::protocol::v777::play::clientbound::tag_query::transaction_id},
        refrain::reflect::custom_field{"tag", &::refrain::protocol::v777::play::clientbound::tag_query::tag});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::take_item_entity'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::take_item_entity> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::take_item_entity";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"item_id", &::refrain::protocol::v777::play::clientbound::take_item_entity::item_id},
        refrain::reflect::custom_field{"player_id", &::refrain::protocol::v777::play::clientbound::take_item_entity::player_id},
        refrain::reflect::custom_field{"amount", &::refrain::protocol::v777::play::clientbound::take_item_entity::amount});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::teleport_entity'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::teleport_entity> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::teleport_entity";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::play::clientbound::teleport_entity::id},
        refrain::reflect::custom_field{"change", &::refrain::protocol::v777::play::clientbound::teleport_entity::change},
        refrain::reflect::custom_field{"relatives", &::refrain::protocol::v777::play::clientbound::teleport_entity::relatives},
        refrain::reflect::custom_field{"on_ground", &::refrain::protocol::v777::play::clientbound::teleport_entity::on_ground});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::test_instance_block_status'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::test_instance_block_status> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::test_instance_block_status";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"status", &::refrain::protocol::v777::play::clientbound::test_instance_block_status::status},
        refrain::reflect::custom_field{"size", &::refrain::protocol::v777::play::clientbound::test_instance_block_status::size});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::ticking_state'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::ticking_state> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::ticking_state";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"tick_rate", &::refrain::protocol::v777::play::clientbound::ticking_state::tick_rate},
        refrain::reflect::custom_field{"is_frozen", &::refrain::protocol::v777::play::clientbound::ticking_state::is_frozen});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::ticking_step'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::ticking_step> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::ticking_step";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"tick_steps", &::refrain::protocol::v777::play::clientbound::ticking_step::tick_steps});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::transfer'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::transfer> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::transfer";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"host", &::refrain::protocol::v777::play::clientbound::transfer::host},
        refrain::reflect::custom_field{"port", &::refrain::protocol::v777::play::clientbound::transfer::port});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::update_advancements'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::update_advancements> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::update_advancements";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"should_reset", &::refrain::protocol::v777::play::clientbound::update_advancements::should_reset},
        refrain::reflect::custom_field{"added", &::refrain::protocol::v777::play::clientbound::update_advancements::added},
        refrain::reflect::custom_field{"removed", &::refrain::protocol::v777::play::clientbound::update_advancements::removed},
        refrain::reflect::custom_field{"progress", &::refrain::protocol::v777::play::clientbound::update_advancements::progress},
        refrain::reflect::custom_field{"show_advancements", &::refrain::protocol::v777::play::clientbound::update_advancements::show_advancements});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::update_attributes'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::update_attributes> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::update_attributes";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"get_entity_id", &::refrain::protocol::v777::play::clientbound::update_attributes::get_entity_id},
        refrain::reflect::custom_field{"get_values", &::refrain::protocol::v777::play::clientbound::update_attributes::get_values});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::update_mob_effect'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::update_mob_effect> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::update_mob_effect";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"entity_id", &::refrain::protocol::v777::play::clientbound::update_mob_effect::entity_id},
        refrain::reflect::custom_field{"effect", &::refrain::protocol::v777::play::clientbound::update_mob_effect::effect},
        refrain::reflect::custom_field{"effect_amplifier", &::refrain::protocol::v777::play::clientbound::update_mob_effect::effect_amplifier},
        refrain::reflect::custom_field{"effect_duration_ticks", &::refrain::protocol::v777::play::clientbound::update_mob_effect::effect_duration_ticks},
        refrain::reflect::custom_field{"flags_", &::refrain::protocol::v777::play::clientbound::update_mob_effect::flags_});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::update_recipes'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::update_recipes> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::update_recipes";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"item_sets", &::refrain::protocol::v777::play::clientbound::update_recipes::item_sets},
        refrain::reflect::custom_field{"stonecutter_recipes", &::refrain::protocol::v777::play::clientbound::update_recipes::stonecutter_recipes});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::update_tags'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::update_tags> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::update_tags";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"tags", &::refrain::protocol::v777::play::clientbound::update_tags::tags});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::projectile_power'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::projectile_power> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::projectile_power";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::play::clientbound::projectile_power::id},
        refrain::reflect::custom_field{"acceleration_power", &::refrain::protocol::v777::play::clientbound::projectile_power::acceleration_power});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::custom_report_details'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::custom_report_details> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::custom_report_details";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"details", &::refrain::protocol::v777::play::clientbound::custom_report_details::details});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::server_links'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::server_links> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::server_links";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"links", &::refrain::protocol::v777::play::clientbound::server_links::links});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::waypoint'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::waypoint> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::waypoint";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"payload", &::refrain::protocol::v777::play::clientbound::waypoint::payload});
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::clear_dialog'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::clear_dialog> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::clear_dialog";
    static constexpr auto fields = std::make_tuple();
};

/// Generated RSC packet 'refrain::protocol::v777::play::clientbound::show_dialog'.
template <> struct custom_traits<::refrain::protocol::v777::play::clientbound::show_dialog> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::clientbound::show_dialog";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"dialog", &::refrain::protocol::v777::play::clientbound::show_dialog::dialog});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::accept_teleportation'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::accept_teleportation> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::accept_teleportation";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::play::serverbound::accept_teleportation::id},
        refrain::reflect::custom_field{"x", &::refrain::protocol::v777::play::serverbound::accept_teleportation::x},
        refrain::reflect::custom_field{"y", &::refrain::protocol::v777::play::serverbound::accept_teleportation::y},
        refrain::reflect::custom_field{"z", &::refrain::protocol::v777::play::serverbound::accept_teleportation::z},
        refrain::reflect::custom_field{"y_rot", &::refrain::protocol::v777::play::serverbound::accept_teleportation::y_rot},
        refrain::reflect::custom_field{"x_rot", &::refrain::protocol::v777::play::serverbound::accept_teleportation::x_rot});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::chat_command'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::chat_command> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::chat_command";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"command", &::refrain::protocol::v777::play::serverbound::chat_command::command});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::chat'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::chat> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::chat";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"message", &::refrain::protocol::v777::play::serverbound::chat::message},
        refrain::reflect::custom_field{"timestamp", &::refrain::protocol::v777::play::serverbound::chat::timestamp},
        refrain::reflect::custom_field{"salt", &::refrain::protocol::v777::play::serverbound::chat::salt},
        refrain::reflect::custom_field{"signature", &::refrain::protocol::v777::play::serverbound::chat::signature},
        refrain::reflect::custom_field{"offset", &::refrain::protocol::v777::play::serverbound::chat::offset},
        refrain::reflect::custom_field{"acknowledged", &::refrain::protocol::v777::play::serverbound::chat::acknowledged},
        refrain::reflect::custom_field{"checksum", &::refrain::protocol::v777::play::serverbound::chat::checksum});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::chunk_batch_received'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::chunk_batch_received> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::chunk_batch_received";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"desired_chunks", &::refrain::protocol::v777::play::serverbound::chunk_batch_received::desired_chunks});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::client_information'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::client_information> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::client_information";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"information", &::refrain::protocol::v777::play::serverbound::client_information::information});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::keep_alive'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::keep_alive> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::keep_alive";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::play::serverbound::keep_alive::id});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::move_player_pos'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::move_player_pos> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::move_player_pos";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"x", &::refrain::protocol::v777::play::serverbound::move_player_pos::x},
        refrain::reflect::custom_field{"y", &::refrain::protocol::v777::play::serverbound::move_player_pos::y},
        refrain::reflect::custom_field{"z", &::refrain::protocol::v777::play::serverbound::move_player_pos::z},
        refrain::reflect::custom_field{"flags", &::refrain::protocol::v777::play::serverbound::move_player_pos::flags});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::move_player_pos_rot'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::move_player_pos_rot> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::move_player_pos_rot";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"x", &::refrain::protocol::v777::play::serverbound::move_player_pos_rot::x},
        refrain::reflect::custom_field{"y", &::refrain::protocol::v777::play::serverbound::move_player_pos_rot::y},
        refrain::reflect::custom_field{"z", &::refrain::protocol::v777::play::serverbound::move_player_pos_rot::z},
        refrain::reflect::custom_field{"y_rot", &::refrain::protocol::v777::play::serverbound::move_player_pos_rot::y_rot},
        refrain::reflect::custom_field{"x_rot", &::refrain::protocol::v777::play::serverbound::move_player_pos_rot::x_rot},
        refrain::reflect::custom_field{"flags", &::refrain::protocol::v777::play::serverbound::move_player_pos_rot::flags});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::move_player_rot'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::move_player_rot> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::move_player_rot";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"y_rot", &::refrain::protocol::v777::play::serverbound::move_player_rot::y_rot},
        refrain::reflect::custom_field{"x_rot", &::refrain::protocol::v777::play::serverbound::move_player_rot::x_rot},
        refrain::reflect::custom_field{"flags", &::refrain::protocol::v777::play::serverbound::move_player_rot::flags});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::move_player_status_only'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::move_player_status_only> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::move_player_status_only";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"flags", &::refrain::protocol::v777::play::serverbound::move_player_status_only::flags});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::player_action'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::player_action> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::player_action";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"action", &::refrain::protocol::v777::play::serverbound::player_action::action},
        refrain::reflect::custom_field{"position", &::refrain::protocol::v777::play::serverbound::player_action::position},
        refrain::reflect::custom_field{"direction", &::refrain::protocol::v777::play::serverbound::player_action::direction},
        refrain::reflect::custom_field{"sequence", &::refrain::protocol::v777::play::serverbound::player_action::sequence});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::player_loaded'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::player_loaded> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::player_loaded";
    static constexpr auto fields = std::make_tuple();
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::set_carried_item'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::set_carried_item> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::set_carried_item";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"slot", &::refrain::protocol::v777::play::serverbound::set_carried_item::slot});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::use_item_on'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::use_item_on> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::use_item_on";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"hand", &::refrain::protocol::v777::play::serverbound::use_item_on::hand},
        refrain::reflect::custom_field{"position", &::refrain::protocol::v777::play::serverbound::use_item_on::position},
        refrain::reflect::custom_field{"face", &::refrain::protocol::v777::play::serverbound::use_item_on::face},
        refrain::reflect::custom_field{"click_x", &::refrain::protocol::v777::play::serverbound::use_item_on::click_x},
        refrain::reflect::custom_field{"click_y", &::refrain::protocol::v777::play::serverbound::use_item_on::click_y},
        refrain::reflect::custom_field{"click_z", &::refrain::protocol::v777::play::serverbound::use_item_on::click_z},
        refrain::reflect::custom_field{"inside", &::refrain::protocol::v777::play::serverbound::use_item_on::inside},
        refrain::reflect::custom_field{"world_border", &::refrain::protocol::v777::play::serverbound::use_item_on::world_border},
        refrain::reflect::custom_field{"sequence", &::refrain::protocol::v777::play::serverbound::use_item_on::sequence});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::attack'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::attack> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::attack";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"entity_id", &::refrain::protocol::v777::play::serverbound::attack::entity_id});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::block_entity_tag_query'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::block_entity_tag_query> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::block_entity_tag_query";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"transaction_id", &::refrain::protocol::v777::play::serverbound::block_entity_tag_query::transaction_id},
        refrain::reflect::custom_field{"pos", &::refrain::protocol::v777::play::serverbound::block_entity_tag_query::pos});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::bundle_item_selected'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::bundle_item_selected> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::bundle_item_selected";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"slot_id", &::refrain::protocol::v777::play::serverbound::bundle_item_selected::slot_id},
        refrain::reflect::custom_field{"selected_item_index", &::refrain::protocol::v777::play::serverbound::bundle_item_selected::selected_item_index});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::change_difficulty'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::change_difficulty> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::change_difficulty";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"difficulty", &::refrain::protocol::v777::play::serverbound::change_difficulty::difficulty});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::change_game_mode'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::change_game_mode> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::change_game_mode";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"mode", &::refrain::protocol::v777::play::serverbound::change_game_mode::mode});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::chat_ack'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::chat_ack> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::chat_ack";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"offset", &::refrain::protocol::v777::play::serverbound::chat_ack::offset});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::chat_command_signed'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::chat_command_signed> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::chat_command_signed";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"command", &::refrain::protocol::v777::play::serverbound::chat_command_signed::command},
        refrain::reflect::custom_field{"time_stamp", &::refrain::protocol::v777::play::serverbound::chat_command_signed::time_stamp},
        refrain::reflect::custom_field{"salt", &::refrain::protocol::v777::play::serverbound::chat_command_signed::salt},
        refrain::reflect::custom_field{"argument_signatures", &::refrain::protocol::v777::play::serverbound::chat_command_signed::argument_signatures},
        refrain::reflect::custom_field{"last_seen_messages", &::refrain::protocol::v777::play::serverbound::chat_command_signed::last_seen_messages});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::chat_session_update'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::chat_session_update> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::chat_session_update";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"session_id", &::refrain::protocol::v777::play::serverbound::chat_session_update::session_id},
        refrain::reflect::custom_field{"profile_public_key", &::refrain::protocol::v777::play::serverbound::chat_session_update::profile_public_key});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::client_command'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::client_command> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::client_command";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"action", &::refrain::protocol::v777::play::serverbound::client_command::action});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::client_tick_end'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::client_tick_end> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::client_tick_end";
    static constexpr auto fields = std::make_tuple();
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::command_suggestion'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::command_suggestion> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::command_suggestion";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::play::serverbound::command_suggestion::id},
        refrain::reflect::custom_field{"command", &::refrain::protocol::v777::play::serverbound::command_suggestion::command});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::configuration_acknowledged'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::configuration_acknowledged> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::configuration_acknowledged";
    static constexpr auto fields = std::make_tuple();
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::container_button_click'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::container_button_click> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::container_button_click";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"container_id", &::refrain::protocol::v777::play::serverbound::container_button_click::container_id},
        refrain::reflect::custom_field{"button_id", &::refrain::protocol::v777::play::serverbound::container_button_click::button_id});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::container_click'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::container_click> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::container_click";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"payload", &::refrain::protocol::v777::play::serverbound::container_click::payload});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::container_close'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::container_close> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::container_close";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"container_id", &::refrain::protocol::v777::play::serverbound::container_close::container_id});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::container_slot_state_changed'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::container_slot_state_changed> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::container_slot_state_changed";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"slot_id", &::refrain::protocol::v777::play::serverbound::container_slot_state_changed::slot_id},
        refrain::reflect::custom_field{"container_id", &::refrain::protocol::v777::play::serverbound::container_slot_state_changed::container_id},
        refrain::reflect::custom_field{"new_state", &::refrain::protocol::v777::play::serverbound::container_slot_state_changed::new_state});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::cookie_response'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::cookie_response> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::cookie_response";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"key", &::refrain::protocol::v777::play::serverbound::cookie_response::key},
        refrain::reflect::custom_field{"payload", &::refrain::protocol::v777::play::serverbound::cookie_response::payload});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::custom_payload'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::custom_payload> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::custom_payload";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"channel", &::refrain::protocol::v777::play::serverbound::custom_payload::channel},
        refrain::reflect::custom_field{"data", &::refrain::protocol::v777::play::serverbound::custom_payload::data});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::debug_subscription_request'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::debug_subscription_request> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::debug_subscription_request";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"payload", &::refrain::protocol::v777::play::serverbound::debug_subscription_request::payload});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::edit_book'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::edit_book> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::edit_book";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"slot", &::refrain::protocol::v777::play::serverbound::edit_book::slot},
        refrain::reflect::custom_field{"pages", &::refrain::protocol::v777::play::serverbound::edit_book::pages},
        refrain::reflect::custom_field{"title", &::refrain::protocol::v777::play::serverbound::edit_book::title});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::entity_tag_query'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::entity_tag_query> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::entity_tag_query";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"transaction_id", &::refrain::protocol::v777::play::serverbound::entity_tag_query::transaction_id},
        refrain::reflect::custom_field{"entity_id", &::refrain::protocol::v777::play::serverbound::entity_tag_query::entity_id});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::interact'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::interact> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::interact";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"entity_id", &::refrain::protocol::v777::play::serverbound::interact::entity_id},
        refrain::reflect::custom_field{"hand", &::refrain::protocol::v777::play::serverbound::interact::hand},
        refrain::reflect::custom_field{"location", &::refrain::protocol::v777::play::serverbound::interact::location},
        refrain::reflect::custom_field{"using_secondary_action", &::refrain::protocol::v777::play::serverbound::interact::using_secondary_action});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::jigsaw_generate'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::jigsaw_generate> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::jigsaw_generate";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"pos", &::refrain::protocol::v777::play::serverbound::jigsaw_generate::pos},
        refrain::reflect::custom_field{"levels", &::refrain::protocol::v777::play::serverbound::jigsaw_generate::levels},
        refrain::reflect::custom_field{"keep_jigsaws", &::refrain::protocol::v777::play::serverbound::jigsaw_generate::keep_jigsaws});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::lock_difficulty'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::lock_difficulty> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::lock_difficulty";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"locked", &::refrain::protocol::v777::play::serverbound::lock_difficulty::locked});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::move_vehicle'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::move_vehicle> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::move_vehicle";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"moving_to", &::refrain::protocol::v777::play::serverbound::move_vehicle::moving_to},
        refrain::reflect::custom_field{"on_ground", &::refrain::protocol::v777::play::serverbound::move_vehicle::on_ground});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::paddle_boat'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::paddle_boat> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::paddle_boat";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"left", &::refrain::protocol::v777::play::serverbound::paddle_boat::left},
        refrain::reflect::custom_field{"right", &::refrain::protocol::v777::play::serverbound::paddle_boat::right});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::pick_item_from_block'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::pick_item_from_block> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::pick_item_from_block";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"pos", &::refrain::protocol::v777::play::serverbound::pick_item_from_block::pos},
        refrain::reflect::custom_field{"include_data", &::refrain::protocol::v777::play::serverbound::pick_item_from_block::include_data});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::pick_item_from_entity'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::pick_item_from_entity> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::pick_item_from_entity";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::play::serverbound::pick_item_from_entity::id},
        refrain::reflect::custom_field{"include_data", &::refrain::protocol::v777::play::serverbound::pick_item_from_entity::include_data});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::ping_request'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::ping_request> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::ping_request";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"time", &::refrain::protocol::v777::play::serverbound::ping_request::time});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::place_recipe'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::place_recipe> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::place_recipe";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"container_id", &::refrain::protocol::v777::play::serverbound::place_recipe::container_id},
        refrain::reflect::custom_field{"recipe", &::refrain::protocol::v777::play::serverbound::place_recipe::recipe},
        refrain::reflect::custom_field{"use_max_items", &::refrain::protocol::v777::play::serverbound::place_recipe::use_max_items});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::player_abilities'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::player_abilities> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::player_abilities";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"is_flying", &::refrain::protocol::v777::play::serverbound::player_abilities::is_flying});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::player_command'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::player_command> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::player_command";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::play::serverbound::player_command::id},
        refrain::reflect::custom_field{"action", &::refrain::protocol::v777::play::serverbound::player_command::action},
        refrain::reflect::custom_field{"data", &::refrain::protocol::v777::play::serverbound::player_command::data});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::player_input'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::player_input> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::player_input";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"input", &::refrain::protocol::v777::play::serverbound::player_input::input});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::pong'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::pong> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::pong";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::play::serverbound::pong::id});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::punch'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::punch> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::punch";
    static constexpr auto fields = std::make_tuple();
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::recipe_book_change_settings'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::recipe_book_change_settings> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::recipe_book_change_settings";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"book_type", &::refrain::protocol::v777::play::serverbound::recipe_book_change_settings::book_type},
        refrain::reflect::custom_field{"is_open", &::refrain::protocol::v777::play::serverbound::recipe_book_change_settings::is_open},
        refrain::reflect::custom_field{"is_filtering", &::refrain::protocol::v777::play::serverbound::recipe_book_change_settings::is_filtering});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::recipe_book_seen_recipe'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::recipe_book_seen_recipe> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::recipe_book_seen_recipe";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"recipe", &::refrain::protocol::v777::play::serverbound::recipe_book_seen_recipe::recipe});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::rename_item'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::rename_item> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::rename_item";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"name", &::refrain::protocol::v777::play::serverbound::rename_item::name});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::resource_pack'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::resource_pack> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::resource_pack";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::play::serverbound::resource_pack::id},
        refrain::reflect::custom_field{"action", &::refrain::protocol::v777::play::serverbound::resource_pack::action});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::seen_advancements'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::seen_advancements> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::seen_advancements";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"payload", &::refrain::protocol::v777::play::serverbound::seen_advancements::payload});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::select_trade'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::select_trade> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::select_trade";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"item", &::refrain::protocol::v777::play::serverbound::select_trade::item});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::set_beacon'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::set_beacon> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::set_beacon";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"primary", &::refrain::protocol::v777::play::serverbound::set_beacon::primary},
        refrain::reflect::custom_field{"secondary", &::refrain::protocol::v777::play::serverbound::set_beacon::secondary});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::set_command_block'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::set_command_block> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::set_command_block";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"pos", &::refrain::protocol::v777::play::serverbound::set_command_block::pos},
        refrain::reflect::custom_field{"command", &::refrain::protocol::v777::play::serverbound::set_command_block::command},
        refrain::reflect::custom_field{"mode", &::refrain::protocol::v777::play::serverbound::set_command_block::mode},
        refrain::reflect::custom_field{"track_output", &::refrain::protocol::v777::play::serverbound::set_command_block::track_output});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::set_command_minecart'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::set_command_minecart> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::set_command_minecart";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"entity", &::refrain::protocol::v777::play::serverbound::set_command_minecart::entity},
        refrain::reflect::custom_field{"command", &::refrain::protocol::v777::play::serverbound::set_command_minecart::command},
        refrain::reflect::custom_field{"track_output", &::refrain::protocol::v777::play::serverbound::set_command_minecart::track_output});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::set_creative_mode_slot'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::set_creative_mode_slot> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::set_creative_mode_slot";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"slot_num", &::refrain::protocol::v777::play::serverbound::set_creative_mode_slot::slot_num},
        refrain::reflect::custom_field{"item_stack", &::refrain::protocol::v777::play::serverbound::set_creative_mode_slot::item_stack});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::set_game_rule'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::set_game_rule> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::set_game_rule";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"entries", &::refrain::protocol::v777::play::serverbound::set_game_rule::entries});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::set_jigsaw_block'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::set_jigsaw_block> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::set_jigsaw_block";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"pos", &::refrain::protocol::v777::play::serverbound::set_jigsaw_block::pos},
        refrain::reflect::custom_field{"name", &::refrain::protocol::v777::play::serverbound::set_jigsaw_block::name},
        refrain::reflect::custom_field{"target", &::refrain::protocol::v777::play::serverbound::set_jigsaw_block::target},
        refrain::reflect::custom_field{"pool", &::refrain::protocol::v777::play::serverbound::set_jigsaw_block::pool},
        refrain::reflect::custom_field{"final_state", &::refrain::protocol::v777::play::serverbound::set_jigsaw_block::final_state},
        refrain::reflect::custom_field{"joint", &::refrain::protocol::v777::play::serverbound::set_jigsaw_block::joint},
        refrain::reflect::custom_field{"selection_priority", &::refrain::protocol::v777::play::serverbound::set_jigsaw_block::selection_priority},
        refrain::reflect::custom_field{"placement_priority", &::refrain::protocol::v777::play::serverbound::set_jigsaw_block::placement_priority});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::set_structure_block'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::set_structure_block> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::set_structure_block";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"pos", &::refrain::protocol::v777::play::serverbound::set_structure_block::pos},
        refrain::reflect::custom_field{"update_type", &::refrain::protocol::v777::play::serverbound::set_structure_block::update_type},
        refrain::reflect::custom_field{"mode", &::refrain::protocol::v777::play::serverbound::set_structure_block::mode},
        refrain::reflect::custom_field{"name", &::refrain::protocol::v777::play::serverbound::set_structure_block::name},
        refrain::reflect::custom_field{"offset", &::refrain::protocol::v777::play::serverbound::set_structure_block::offset},
        refrain::reflect::custom_field{"size", &::refrain::protocol::v777::play::serverbound::set_structure_block::size},
        refrain::reflect::custom_field{"mirror", &::refrain::protocol::v777::play::serverbound::set_structure_block::mirror},
        refrain::reflect::custom_field{"rotation", &::refrain::protocol::v777::play::serverbound::set_structure_block::rotation},
        refrain::reflect::custom_field{"data", &::refrain::protocol::v777::play::serverbound::set_structure_block::data},
        refrain::reflect::custom_field{"integrity", &::refrain::protocol::v777::play::serverbound::set_structure_block::integrity},
        refrain::reflect::custom_field{"mirror_2", &::refrain::protocol::v777::play::serverbound::set_structure_block::mirror_2},
        refrain::reflect::custom_field{"rotation_2", &::refrain::protocol::v777::play::serverbound::set_structure_block::rotation_2},
        refrain::reflect::custom_field{"data_2", &::refrain::protocol::v777::play::serverbound::set_structure_block::data_2},
        refrain::reflect::custom_field{"integrity_2", &::refrain::protocol::v777::play::serverbound::set_structure_block::integrity_2},
        refrain::reflect::custom_field{"seed", &::refrain::protocol::v777::play::serverbound::set_structure_block::seed},
        refrain::reflect::custom_field{"field_15", &::refrain::protocol::v777::play::serverbound::set_structure_block::field_15});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::set_test_block'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::set_test_block> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::set_test_block";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"position", &::refrain::protocol::v777::play::serverbound::set_test_block::position},
        refrain::reflect::custom_field{"mode", &::refrain::protocol::v777::play::serverbound::set_test_block::mode},
        refrain::reflect::custom_field{"message", &::refrain::protocol::v777::play::serverbound::set_test_block::message});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::sign_update'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::sign_update> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::sign_update";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"pos", &::refrain::protocol::v777::play::serverbound::sign_update::pos},
        refrain::reflect::custom_field{"lines", &::refrain::protocol::v777::play::serverbound::sign_update::lines},
        refrain::reflect::custom_field{"slot", &::refrain::protocol::v777::play::serverbound::sign_update::slot});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::spectator_action'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::spectator_action> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::spectator_action";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"spectate_entity_id", &::refrain::protocol::v777::play::serverbound::spectator_action::spectate_entity_id});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::teleport_to_entity'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::teleport_to_entity> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::teleport_to_entity";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"uuid", &::refrain::protocol::v777::play::serverbound::teleport_to_entity::uuid});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::test_instance_block_action'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::test_instance_block_action> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::test_instance_block_action";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"pos", &::refrain::protocol::v777::play::serverbound::test_instance_block_action::pos},
        refrain::reflect::custom_field{"action", &::refrain::protocol::v777::play::serverbound::test_instance_block_action::action},
        refrain::reflect::custom_field{"data", &::refrain::protocol::v777::play::serverbound::test_instance_block_action::data});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::use_item'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::use_item> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::use_item";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"hand", &::refrain::protocol::v777::play::serverbound::use_item::hand},
        refrain::reflect::custom_field{"sequence", &::refrain::protocol::v777::play::serverbound::use_item::sequence},
        refrain::reflect::custom_field{"y_rot", &::refrain::protocol::v777::play::serverbound::use_item::y_rot},
        refrain::reflect::custom_field{"x_rot", &::refrain::protocol::v777::play::serverbound::use_item::x_rot});
};

/// Generated RSC packet 'refrain::protocol::v777::play::serverbound::custom_click_action'.
template <> struct custom_traits<::refrain::protocol::v777::play::serverbound::custom_click_action> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::play::serverbound::custom_click_action";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::play::serverbound::custom_click_action::id},
        refrain::reflect::custom_field{"payload", &::refrain::protocol::v777::play::serverbound::custom_click_action::payload});
};

/// Generated RSC packet 'refrain::protocol::v777::status::clientbound::status_response'.
template <> struct custom_traits<::refrain::protocol::v777::status::clientbound::status_response> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::status::clientbound::status_response";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"json", &::refrain::protocol::v777::status::clientbound::status_response::json});
};

/// Generated RSC packet 'refrain::protocol::v777::status::clientbound::pong_response'.
template <> struct custom_traits<::refrain::protocol::v777::status::clientbound::pong_response> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::status::clientbound::pong_response";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"time", &::refrain::protocol::v777::status::clientbound::pong_response::time});
};

/// Generated RSC packet 'refrain::protocol::v777::status::serverbound::status_request'.
template <> struct custom_traits<::refrain::protocol::v777::status::serverbound::status_request> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::status::serverbound::status_request";
    static constexpr auto fields = std::make_tuple();
};

/// Generated RSC packet 'refrain::protocol::v777::status::serverbound::ping_request'.
template <> struct custom_traits<::refrain::protocol::v777::status::serverbound::ping_request> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::status::serverbound::ping_request";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"time", &::refrain::protocol::v777::status::serverbound::ping_request::time});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_at_entity_payload'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_at_entity_payload> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_at_entity_payload";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"entity", &::refrain::protocol::v777::wire::wire_at_entity_payload::entity},
        refrain::reflect::custom_field{"to_anchor", &::refrain::protocol::v777::wire::wire_at_entity_payload::to_anchor});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_entries_entry'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_entries_entry> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_entries_entry";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"field_0", &::refrain::protocol::v777::wire::wire_entries_entry::field_0},
        refrain::reflect::custom_field{"field_1", &::refrain::protocol::v777::wire::wire_entries_entry::field_1});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_message_signature'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_message_signature> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_message_signature";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"field_0", &::refrain::protocol::v777::wire::wire_message_signature::field_0});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_optional_payload'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_optional_payload> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_optional_payload";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"field_0", &::refrain::protocol::v777::wire::wire_optional_payload::field_0},
        refrain::reflect::custom_field{"field_1", &::refrain::protocol::v777::wire::wire_optional_payload::field_1},
        refrain::reflect::custom_field{"field_2", &::refrain::protocol::v777::wire::wire_optional_payload::field_2});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_attribute_snapshot'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_attribute_snapshot> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_attribute_snapshot";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::wire::wire_attribute_snapshot::id},
        refrain::reflect::custom_field{"amount", &::refrain::protocol::v777::wire::wire_attribute_snapshot::amount},
        refrain::reflect::custom_field{"operation", &::refrain::protocol::v777::wire::wire_attribute_snapshot::operation});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_get_values'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_get_values> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_get_values";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"attribute", &::refrain::protocol::v777::wire::wire_get_values::attribute},
        refrain::reflect::custom_field{"base", &::refrain::protocol::v777::wire::wire_get_values::base},
        refrain::reflect::custom_field{"modifiers", &::refrain::protocol::v777::wire::wire_get_values::modifiers});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_entry_3'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_entry_3> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_entry_3";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"name", &::refrain::protocol::v777::wire::wire_entry_3::name},
        refrain::reflect::custom_field{"signature", &::refrain::protocol::v777::wire::wire_entry_3::signature});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_argument_signatures'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_argument_signatures> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_argument_signatures";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"entries", &::refrain::protocol::v777::wire::wire_argument_signatures::entries});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_update'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_update> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_update";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"offset", &::refrain::protocol::v777::wire::wire_update::offset},
        refrain::reflect::custom_field{"acknowledged", &::refrain::protocol::v777::wire::wire_update::acknowledged},
        refrain::reflect::custom_field{"checksum", &::refrain::protocol::v777::wire::wire_update::checksum});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_data'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_data> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_data";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"expires_at", &::refrain::protocol::v777::wire::wire_data::expires_at},
        refrain::reflect::custom_field{"key", &::refrain::protocol::v777::wire::wire_data::key},
        refrain::reflect::custom_field{"key_signature", &::refrain::protocol::v777::wire::wire_data::key_signature});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_entry_4'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_entry_4> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_entry_4";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"game_rule_key", &::refrain::protocol::v777::wire::wire_entry_4::game_rule_key},
        refrain::reflect::custom_field{"value", &::refrain::protocol::v777::wire::wire_entry_4::value});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_data_3'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_data_3> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_data_3";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"test", &::refrain::protocol::v777::wire::wire_data_3::test},
        refrain::reflect::custom_field{"size", &::refrain::protocol::v777::wire::wire_data_3::size},
        refrain::reflect::custom_field{"rotation", &::refrain::protocol::v777::wire::wire_data_3::rotation},
        refrain::reflect::custom_field{"ignore_entities", &::refrain::protocol::v777::wire::wire_data_3::ignore_entities},
        refrain::reflect::custom_field{"status", &::refrain::protocol::v777::wire::wire_data_3::status},
        refrain::reflect::custom_field{"error_message", &::refrain::protocol::v777::wire::wire_data_3::error_message});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_untrusted_entry'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_untrusted_entry> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_untrusted_entry";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"type_", &::refrain::protocol::v777::wire::wire_untrusted_entry::type_},
        refrain::reflect::custom_field{"link", &::refrain::protocol::v777::wire::wire_untrusted_entry::link});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_chunk_biome_data'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_chunk_biome_data> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_chunk_biome_data";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"pos", &::refrain::protocol::v777::wire::wire_chunk_biome_data::pos},
        refrain::reflect::custom_field{"buffer", &::refrain::protocol::v777::wire::wire_chunk_biome_data::buffer});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_entry'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_entry> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_entry";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"text", &::refrain::protocol::v777::wire::wire_entry::text},
        refrain::reflect::custom_field{"tooltip", &::refrain::protocol::v777::wire::wire_entry::tooltip});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_chat_type_decoration'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_chat_type_decoration> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_chat_type_decoration";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"translation_key", &::refrain::protocol::v777::wire::wire_chat_type_decoration::translation_key},
        refrain::reflect::custom_field{"parameters", &::refrain::protocol::v777::wire::wire_chat_type_decoration::parameters},
        refrain::reflect::custom_field{"style", &::refrain::protocol::v777::wire::wire_chat_type_decoration::style});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_chat_type'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_chat_type> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_chat_type";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"chat", &::refrain::protocol::v777::wire::wire_chat_type::chat},
        refrain::reflect::custom_field{"narration", &::refrain::protocol::v777::wire::wire_chat_type::narration});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_bound'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_bound> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_bound";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"chat_type", &::refrain::protocol::v777::wire::wire_bound::chat_type},
        refrain::reflect::custom_field{"name", &::refrain::protocol::v777::wire::wire_bound::name},
        refrain::reflect::custom_field{"target_name", &::refrain::protocol::v777::wire::wire_bound::target_name});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_packed_registry_entry'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_packed_registry_entry> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_packed_registry_entry";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::wire::wire_packed_registry_entry::id},
        refrain::reflect::custom_field{"data", &::refrain::protocol::v777::wire::wire_packed_registry_entry::data});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_sound_event'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_sound_event> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_sound_event";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"location", &::refrain::protocol::v777::wire::wire_sound_event::location},
        refrain::reflect::custom_field{"fixed_range", &::refrain::protocol::v777::wire::wire_sound_event::fixed_range});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_explosion_particle_info'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_explosion_particle_info> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_explosion_particle_info";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"particle", &::refrain::protocol::v777::wire::wire_explosion_particle_info::particle},
        refrain::reflect::custom_field{"scaling", &::refrain::protocol::v777::wire::wire_explosion_particle_info::scaling},
        refrain::reflect::custom_field{"speed", &::refrain::protocol::v777::wire::wire_explosion_particle_info::speed});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_block_entities_data'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_block_entities_data> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_block_entities_data";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"packed_xz", &::refrain::protocol::v777::wire::wire_block_entities_data::packed_xz},
        refrain::reflect::custom_field{"y", &::refrain::protocol::v777::wire::wire_block_entities_data::y},
        refrain::reflect::custom_field{"type_", &::refrain::protocol::v777::wire::wire_block_entities_data::type_},
        refrain::reflect::custom_field{"tag", &::refrain::protocol::v777::wire::wire_block_entities_data::tag});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_clientbound_level_chunk_packet_data'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_clientbound_level_chunk_packet_data> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_clientbound_level_chunk_packet_data";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"heightmaps", &::refrain::protocol::v777::wire::wire_clientbound_level_chunk_packet_data::heightmaps},
        refrain::reflect::custom_field{"buffer", &::refrain::protocol::v777::wire::wire_clientbound_level_chunk_packet_data::buffer},
        refrain::reflect::custom_field{"block_entities_data", &::refrain::protocol::v777::wire::wire_clientbound_level_chunk_packet_data::block_entities_data});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_light_data'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_light_data> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_light_data";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"sky_y_mask", &::refrain::protocol::v777::wire::wire_light_data::sky_y_mask},
        refrain::reflect::custom_field{"block_y_mask", &::refrain::protocol::v777::wire::wire_light_data::block_y_mask},
        refrain::reflect::custom_field{"empty_sky_y_mask", &::refrain::protocol::v777::wire::wire_light_data::empty_sky_y_mask},
        refrain::reflect::custom_field{"empty_block_y_mask", &::refrain::protocol::v777::wire::wire_light_data::empty_block_y_mask},
        refrain::reflect::custom_field{"sky_updates", &::refrain::protocol::v777::wire::wire_light_data::sky_updates},
        refrain::reflect::custom_field{"block_updates", &::refrain::protocol::v777::wire::wire_light_data::block_updates});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_global_pos'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_global_pos> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_global_pos";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"dimension", &::refrain::protocol::v777::wire::wire_global_pos::dimension},
        refrain::reflect::custom_field{"pos", &::refrain::protocol::v777::wire::wire_global_pos::pos});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_common_player_spawn_info'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_common_player_spawn_info> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_common_player_spawn_info";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"dimension_type", &::refrain::protocol::v777::wire::wire_common_player_spawn_info::dimension_type},
        refrain::reflect::custom_field{"dimension", &::refrain::protocol::v777::wire::wire_common_player_spawn_info::dimension},
        refrain::reflect::custom_field{"seed", &::refrain::protocol::v777::wire::wire_common_player_spawn_info::seed},
        refrain::reflect::custom_field{"game_type", &::refrain::protocol::v777::wire::wire_common_player_spawn_info::game_type},
        refrain::reflect::custom_field{"previous_game_type", &::refrain::protocol::v777::wire::wire_common_player_spawn_info::previous_game_type},
        refrain::reflect::custom_field{"is_debug", &::refrain::protocol::v777::wire::wire_common_player_spawn_info::is_debug},
        refrain::reflect::custom_field{"is_flat", &::refrain::protocol::v777::wire::wire_common_player_spawn_info::is_flat},
        refrain::reflect::custom_field{"last_death_location", &::refrain::protocol::v777::wire::wire_common_player_spawn_info::last_death_location},
        refrain::reflect::custom_field{"portal_cooldown", &::refrain::protocol::v777::wire::wire_common_player_spawn_info::portal_cooldown},
        refrain::reflect::custom_field{"sea_level", &::refrain::protocol::v777::wire::wire_common_player_spawn_info::sea_level});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_map_decoration'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_map_decoration> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_map_decoration";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"type_", &::refrain::protocol::v777::wire::wire_map_decoration::type_},
        refrain::reflect::custom_field{"x", &::refrain::protocol::v777::wire::wire_map_decoration::x},
        refrain::reflect::custom_field{"y", &::refrain::protocol::v777::wire::wire_map_decoration::y},
        refrain::reflect::custom_field{"rot", &::refrain::protocol::v777::wire::wire_map_decoration::rot},
        refrain::reflect::custom_field{"name", &::refrain::protocol::v777::wire::wire_map_decoration::name});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_lerp_steps'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_lerp_steps> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_lerp_steps";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"position", &::refrain::protocol::v777::wire::wire_lerp_steps::position},
        refrain::reflect::custom_field{"movement", &::refrain::protocol::v777::wire::wire_lerp_steps::movement},
        refrain::reflect::custom_field{"y_rot", &::refrain::protocol::v777::wire::wire_lerp_steps::y_rot},
        refrain::reflect::custom_field{"x_rot", &::refrain::protocol::v777::wire::wire_lerp_steps::x_rot},
        refrain::reflect::custom_field{"weight", &::refrain::protocol::v777::wire::wire_lerp_steps::weight});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_packed'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_packed> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_packed";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"entries", &::refrain::protocol::v777::wire::wire_packed::entries});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_body'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_body> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_body";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"content", &::refrain::protocol::v777::wire::wire_body::content},
        refrain::reflect::custom_field{"time_stamp", &::refrain::protocol::v777::wire::wire_body::time_stamp},
        refrain::reflect::custom_field{"salt", &::refrain::protocol::v777::wire::wire_body::salt},
        refrain::reflect::custom_field{"last_seen", &::refrain::protocol::v777::wire::wire_body::last_seen});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_entry_2'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_entry_2> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_entry_2";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"contents", &::refrain::protocol::v777::wire::wire_entry_2::contents},
        refrain::reflect::custom_field{"flags_", &::refrain::protocol::v777::wire::wire_entry_2::flags_});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_recipe_display_id'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_recipe_display_id> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_recipe_display_id";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"index", &::refrain::protocol::v777::wire::wire_recipe_display_id::index});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_type_settings'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_type_settings> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_type_settings";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"open", &::refrain::protocol::v777::wire::wire_type_settings::open},
        refrain::reflect::custom_field{"filtering", &::refrain::protocol::v777::wire::wire_type_settings::filtering});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_book_settings'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_book_settings> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_book_settings";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"crafting", &::refrain::protocol::v777::wire::wire_book_settings::crafting},
        refrain::reflect::custom_field{"furnace", &::refrain::protocol::v777::wire::wire_book_settings::furnace},
        refrain::reflect::custom_field{"blast_furnace", &::refrain::protocol::v777::wire::wire_book_settings::blast_furnace},
        refrain::reflect::custom_field{"smoker", &::refrain::protocol::v777::wire::wire_book_settings::smoker});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_network_payload'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_network_payload> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_network_payload";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"tags", &::refrain::protocol::v777::wire::wire_network_payload::tags});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_swing_animation'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_swing_animation> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_swing_animation";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"type_", &::refrain::protocol::v777::wire::wire_swing_animation::type_},
        refrain::reflect::custom_field{"duration", &::refrain::protocol::v777::wire::wire_swing_animation::duration});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_advancement_holder'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_advancement_holder> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_advancement_holder";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::protocol::v777::wire::wire_advancement_holder::id},
        refrain::reflect::custom_field{"value", &::refrain::protocol::v777::wire::wire_advancement_holder::value});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_added'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_added> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_added";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"advancement", &::refrain::protocol::v777::wire::wire_added::advancement},
        refrain::reflect::custom_field{"x", &::refrain::protocol::v777::wire::wire_added::x},
        refrain::reflect::custom_field{"y", &::refrain::protocol::v777::wire::wire_added::y});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_weighted_entry'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_weighted_entry> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_weighted_entry";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"weight", &::refrain::protocol::v777::wire::wire_weighted_entry::weight},
        refrain::reflect::custom_field{"value", &::refrain::protocol::v777::wire::wire_weighted_entry::value});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_position_and_rotation'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_position_and_rotation> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_position_and_rotation";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"position", &::refrain::protocol::v777::wire::wire_position_and_rotation::position},
        refrain::reflect::custom_field{"y_rot", &::refrain::protocol::v777::wire::wire_position_and_rotation::y_rot},
        refrain::reflect::custom_field{"x_rot", &::refrain::protocol::v777::wire::wire_position_and_rotation::x_rot});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_position_move_rotation'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_position_move_rotation> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_position_move_rotation";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"position", &::refrain::protocol::v777::wire::wire_position_move_rotation::position},
        refrain::reflect::custom_field{"delta_movement", &::refrain::protocol::v777::wire::wire_position_move_rotation::delta_movement},
        refrain::reflect::custom_field{"y_rot", &::refrain::protocol::v777::wire::wire_position_move_rotation::y_rot},
        refrain::reflect::custom_field{"x_rot", &::refrain::protocol::v777::wire::wire_position_move_rotation::x_rot});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_vec3'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_vec3> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_vec3";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"x", &::refrain::protocol::v777::wire::wire_vec3::x},
        refrain::reflect::custom_field{"y", &::refrain::protocol::v777::wire::wire_vec3::y},
        refrain::reflect::custom_field{"z", &::refrain::protocol::v777::wire::wire_vec3::z});
};

/// Generated RSC struct 'refrain::protocol::v777::wire::wire_vec3i'.
template <> struct custom_traits<::refrain::protocol::v777::wire::wire_vec3i> {
    static constexpr std::string_view type_name = "refrain::protocol::v777::wire::wire_vec3i";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"x", &::refrain::protocol::v777::wire::wire_vec3i::x},
        refrain::reflect::custom_field{"y", &::refrain::protocol::v777::wire::wire_vec3i::y},
        refrain::reflect::custom_field{"z", &::refrain::protocol::v777::wire::wire_vec3i::z});
};

/// Generated RSC struct 'refrain::server::config::log_options'.
template <> struct custom_traits<::refrain::server::config::log_options> {
    static constexpr std::string_view type_name = "refrain::server::config::log_options";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"level", &::refrain::server::config::log_options::level});
};

/// Generated RSC struct 'refrain::server::config::host'.
template <> struct custom_traits<::refrain::server::config::host> {
    static constexpr std::string_view type_name = "refrain::server::config::host";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"banner", &::refrain::server::config::host::banner},
        refrain::reflect::custom_field{"logging", &::refrain::server::config::host::logging});
};

/// Generated RSC struct 'refrain::server::config::runtime'.
template <> struct custom_traits<::refrain::server::config::runtime> {
    static constexpr std::string_view type_name = "refrain::server::config::runtime";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"watchdog_timeout_ms", &::refrain::server::config::runtime::watchdog_timeout_ms},
        refrain::reflect::custom_field{"generation_min_credits", &::refrain::server::config::runtime::generation_min_credits},
        refrain::reflect::custom_field{"generation_max_credits", &::refrain::server::config::runtime::generation_max_credits});
};

/// Generated RSC struct 'refrain::server::config::world'.
template <> struct custom_traits<::refrain::server::config::world> {
    static constexpr std::string_view type_name = "refrain::server::config::world";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"path", &::refrain::server::config::world::path},
        refrain::reflect::custom_field{"level_name", &::refrain::server::config::world::level_name},
        refrain::reflect::custom_field{"allow_nether", &::refrain::server::config::world::allow_nether});
};

/// Generated RSC struct 'refrain::server::config::storage'.
template <> struct custom_traits<::refrain::server::config::storage> {
    static constexpr std::string_view type_name = "refrain::server::config::storage";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"zstd_level", &::refrain::server::config::storage::zstd_level},
        refrain::reflect::custom_field{"zstd_near_level", &::refrain::server::config::storage::zstd_near_level},
        refrain::reflect::custom_field{"zstd_mid_level", &::refrain::server::config::storage::zstd_mid_level},
        refrain::reflect::custom_field{"zstd_far_level", &::refrain::server::config::storage::zstd_far_level},
        refrain::reflect::custom_field{"zstd_near_radius", &::refrain::server::config::storage::zstd_near_radius},
        refrain::reflect::custom_field{"zstd_mid_radius", &::refrain::server::config::storage::zstd_mid_radius},
        refrain::reflect::custom_field{"autosave_interval_ticks", &::refrain::server::config::storage::autosave_interval_ticks},
        refrain::reflect::custom_field{"compact_interval_ticks", &::refrain::server::config::storage::compact_interval_ticks},
        refrain::reflect::custom_field{"store_compact_interval_ticks", &::refrain::server::config::storage::store_compact_interval_ticks},
        refrain::reflect::custom_field{"compact_min_bytes", &::refrain::server::config::storage::compact_min_bytes},
        refrain::reflect::custom_field{"compact_garbage_percent", &::refrain::server::config::storage::compact_garbage_percent});
};

/// Generated RSC struct 'refrain::server::config::status_options'.
template <> struct custom_traits<::refrain::server::config::status_options> {
    static constexpr std::string_view type_name = "refrain::server::config::status_options";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"enabled", &::refrain::server::config::status_options::enabled},
        refrain::reflect::custom_field{"motd", &::refrain::server::config::status_options::motd},
        refrain::reflect::custom_field{"max_players", &::refrain::server::config::status_options::max_players});
};

/// Generated RSC struct 'refrain::server::config::broadcast_options'.
template <> struct custom_traits<::refrain::server::config::broadcast_options> {
    static constexpr std::string_view type_name = "refrain::server::config::broadcast_options";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"info_bytes_per_tick", &::refrain::server::config::broadcast_options::info_bytes_per_tick},
        refrain::reflect::custom_field{"queued_info_bytes", &::refrain::server::config::broadcast_options::queued_info_bytes},
        refrain::reflect::custom_field{"visibility_pairs_per_tick", &::refrain::server::config::broadcast_options::visibility_pairs_per_tick},
        refrain::reflect::custom_field{"spawns_per_tick", &::refrain::server::config::broadcast_options::spawns_per_tick});
};

/// Generated RSC struct 'refrain::server::config::stream_options'.
template <> struct custom_traits<::refrain::server::config::stream_options> {
    static constexpr std::string_view type_name = "refrain::server::config::stream_options";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"max_connection_backlog", &::refrain::server::config::stream_options::max_connection_backlog},
        refrain::reflect::custom_field{"max_total_backlog", &::refrain::server::config::stream_options::max_total_backlog});
};

/// Generated RSC struct 'refrain::server::config::network'.
template <> struct custom_traits<::refrain::server::config::network> {
    static constexpr std::string_view type_name = "refrain::server::config::network";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"bind_host", &::refrain::server::config::network::bind_host},
        refrain::reflect::custom_field{"port", &::refrain::server::config::network::port},
        refrain::reflect::custom_field{"online_mode", &::refrain::server::config::network::online_mode},
        refrain::reflect::custom_field{"prevent_proxy_connections", &::refrain::server::config::network::prevent_proxy_connections},
        refrain::reflect::custom_field{"enforce_secure_profile", &::refrain::server::config::network::enforce_secure_profile},
        refrain::reflect::custom_field{"compression_threshold", &::refrain::server::config::network::compression_threshold},
        refrain::reflect::custom_field{"view_distance", &::refrain::server::config::network::view_distance},
        refrain::reflect::custom_field{"simulation_distance", &::refrain::server::config::network::simulation_distance},
        refrain::reflect::custom_field{"entity_tracking_range", &::refrain::server::config::network::entity_tracking_range},
        refrain::reflect::custom_field{"transport_instance", &::refrain::server::config::network::transport_instance},
        refrain::reflect::custom_field{"protocol_instance", &::refrain::server::config::network::protocol_instance},
        refrain::reflect::custom_field{"session_server", &::refrain::server::config::network::session_server},
        refrain::reflect::custom_field{"auth_timeout_ms", &::refrain::server::config::network::auth_timeout_ms},
        refrain::reflect::custom_field{"rate_limit", &::refrain::server::config::network::rate_limit},
        refrain::reflect::custom_field{"player_idle_timeout", &::refrain::server::config::network::player_idle_timeout},
        refrain::reflect::custom_field{"teleport_confirmation", &::refrain::server::config::network::teleport_confirmation},
        refrain::reflect::custom_field{"login_timeout_ms", &::refrain::server::config::network::login_timeout_ms},
        refrain::reflect::custom_field{"max_connections", &::refrain::server::config::network::max_connections},
        refrain::reflect::custom_field{"pre_play_buffer_bytes", &::refrain::server::config::network::pre_play_buffer_bytes},
        refrain::reflect::custom_field{"max_inbound_packets", &::refrain::server::config::network::max_inbound_packets},
        refrain::reflect::custom_field{"max_inbound_bytes", &::refrain::server::config::network::max_inbound_bytes},
        refrain::reflect::custom_field{"max_inbound_packets_total", &::refrain::server::config::network::max_inbound_packets_total},
        refrain::reflect::custom_field{"max_inbound_bytes_total", &::refrain::server::config::network::max_inbound_bytes_total},
        refrain::reflect::custom_field{"max_connection_tasks", &::refrain::server::config::network::max_connection_tasks},
        refrain::reflect::custom_field{"max_connection_task_bytes", &::refrain::server::config::network::max_connection_task_bytes},
        refrain::reflect::custom_field{"connection_task_drain_ms", &::refrain::server::config::network::connection_task_drain_ms},
        refrain::reflect::custom_field{"resource_pack_directory", &::refrain::server::config::network::resource_pack_directory},
        refrain::reflect::custom_field{"resource_pack_base_url", &::refrain::server::config::network::resource_pack_base_url},
        refrain::reflect::custom_field{"resource_pack_host", &::refrain::server::config::network::resource_pack_host},
        refrain::reflect::custom_field{"resource_pack_required", &::refrain::server::config::network::resource_pack_required},
        refrain::reflect::custom_field{"resource_pack_prompt", &::refrain::server::config::network::resource_pack_prompt},
        refrain::reflect::custom_field{"resource_pack_description", &::refrain::server::config::network::resource_pack_description},
        refrain::reflect::custom_field{"resource_pack_format", &::refrain::server::config::network::resource_pack_format},
        refrain::reflect::custom_field{"resource_pack_min_format", &::refrain::server::config::network::resource_pack_min_format},
        refrain::reflect::custom_field{"resource_pack_max_format", &::refrain::server::config::network::resource_pack_max_format},
        refrain::reflect::custom_field{"resource_pack_max_archive_bytes", &::refrain::server::config::network::resource_pack_max_archive_bytes},
        refrain::reflect::custom_field{"resource_pack_max_content_bytes", &::refrain::server::config::network::resource_pack_max_content_bytes},
        refrain::reflect::custom_field{"status", &::refrain::server::config::network::status},
        refrain::reflect::custom_field{"broadcast", &::refrain::server::config::network::broadcast},
        refrain::reflect::custom_field{"chunk_stream", &::refrain::server::config::network::chunk_stream});
};

/// Generated RSC struct 'refrain::server::config::permission_defaults'.
template <> struct custom_traits<::refrain::server::config::permission_defaults> {
    static constexpr std::string_view type_name = "refrain::server::config::permission_defaults";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"default", &::refrain::server::config::permission_defaults::default_},
        refrain::reflect::custom_field{"nodes", &::refrain::server::config::permission_defaults::nodes});
};

/// Generated RSC struct 'refrain::server::config::operator_rules'.
template <> struct custom_traits<::refrain::server::config::operator_rules> {
    static constexpr std::string_view type_name = "refrain::server::config::operator_rules";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"min_level", &::refrain::server::config::operator_rules::min_level},
        refrain::reflect::custom_field{"nodes", &::refrain::server::config::operator_rules::nodes});
};

/// Generated RSC struct 'refrain::server::config::operator_list'.
template <> struct custom_traits<::refrain::server::config::operator_list> {
    static constexpr std::string_view type_name = "refrain::server::config::operator_list";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"players", &::refrain::server::config::operator_list::players});
};

/// Generated RSC struct 'refrain::server::config::permissions'.
template <> struct custom_traits<::refrain::server::config::permissions> {
    static constexpr std::string_view type_name = "refrain::server::config::permissions";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"defaults", &::refrain::server::config::permissions::defaults},
        refrain::reflect::custom_field{"op", &::refrain::server::config::permissions::op},
        refrain::reflect::custom_field{"ops", &::refrain::server::config::permissions::ops},
        refrain::reflect::custom_field{"grants", &::refrain::server::config::permissions::grants},
        refrain::reflect::custom_field{"groups", &::refrain::server::config::permissions::groups},
        refrain::reflect::custom_field{"contexts", &::refrain::server::config::permissions::contexts},
        refrain::reflect::custom_field{"context_grants", &::refrain::server::config::permissions::context_grants});
};

/// Generated RSC struct 'refrain::server::config::signature_options'.
template <> struct custom_traits<::refrain::server::config::signature_options> {
    static constexpr std::string_view type_name = "refrain::server::config::signature_options";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"require", &::refrain::server::config::signature_options::require},
        refrain::reflect::custom_field{"policy", &::refrain::server::config::signature_options::policy});
};

/// Generated RSC struct 'refrain::server::config::install_options'.
template <> struct custom_traits<::refrain::server::config::install_options> {
    static constexpr std::string_view type_name = "refrain::server::config::install_options";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"allow_downgrade", &::refrain::server::config::install_options::allow_downgrade},
        refrain::reflect::custom_field{"replace_same_version", &::refrain::server::config::install_options::replace_same_version},
        refrain::reflect::custom_field{"keep_signer_pin", &::refrain::server::config::install_options::keep_signer_pin});
};

/// Generated RSC struct 'refrain::server::config::key_rotation'.
template <> struct custom_traits<::refrain::server::config::key_rotation> {
    static constexpr std::string_view type_name = "refrain::server::config::key_rotation";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"old_key_id", &::refrain::server::config::key_rotation::old_key_id},
        refrain::reflect::custom_field{"new_key_id", &::refrain::server::config::key_rotation::new_key_id});
};

/// Generated RSC struct 'refrain::server::config::mods'.
template <> struct custom_traits<::refrain::server::config::mods> {
    static constexpr std::string_view type_name = "refrain::server::config::mods";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"signature", &::refrain::server::config::mods::signature},
        refrain::reflect::custom_field{"install", &::refrain::server::config::mods::install},
        refrain::reflect::custom_field{"trust", &::refrain::server::config::mods::trust},
        refrain::reflect::custom_field{"rotation", &::refrain::server::config::mods::rotation});
};

/// Generated RSC struct 'refrain::server::config::lifecycle_options'.
template <> struct custom_traits<::refrain::server::config::lifecycle_options> {
    static constexpr std::string_view type_name = "refrain::server::config::lifecycle_options";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"hot_install", &::refrain::server::config::lifecycle_options::hot_install},
        refrain::reflect::custom_field{"hot_reload", &::refrain::server::config::lifecycle_options::hot_reload},
        refrain::reflect::custom_field{"hot_reload_data", &::refrain::server::config::lifecycle_options::hot_reload_data});
};

/// Generated RSC struct 'refrain::server::config::legacy_admin'.
template <> struct custom_traits<::refrain::server::config::legacy_admin> {
    static constexpr std::string_view type_name = "refrain::server::config::legacy_admin";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"operators", &::refrain::server::config::legacy_admin::operators});
};

/// Generated RSC struct 'refrain::server::config::mods_admin'.
template <> struct custom_traits<::refrain::server::config::mods_admin> {
    static constexpr std::string_view type_name = "refrain::server::config::mods_admin";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"lifecycle", &::refrain::server::config::mods_admin::lifecycle},
        refrain::reflect::custom_field{"admin", &::refrain::server::config::mods_admin::admin});
};

/// Generated RSC struct 'refrain::server::submods::console_config'.
template <> struct custom_traits<::refrain::server::submods::console_config> {
    static constexpr std::string_view type_name = "refrain::server::submods::console_config";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"register_command", &::refrain::server::submods::console_config::register_command});
};

/// Generated RSC struct 'refrain::server::submods::session_config'.
template <> struct custom_traits<::refrain::server::submods::session_config> {
    static constexpr std::string_view type_name = "refrain::server::submods::session_config";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"join_events", &::refrain::server::submods::session_config::join_events},
        refrain::reflect::custom_field{"leave_events", &::refrain::server::submods::session_config::leave_events});
};

/// Generated RSC struct 'refrain::server::submods::status_config'.
template <> struct custom_traits<::refrain::server::submods::status_config> {
    static constexpr std::string_view type_name = "refrain::server::submods::status_config";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"provider_slot", &::refrain::server::submods::status_config::provider_slot});
};

/// Generated RSC struct 'refrain::server::submods::tab_config'.
template <> struct custom_traits<::refrain::server::submods::tab_config> {
    static constexpr std::string_view type_name = "refrain::server::submods::tab_config";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"provider_slot", &::refrain::server::submods::tab_config::provider_slot},
        refrain::reflect::custom_field{"encoder_slot", &::refrain::server::submods::tab_config::encoder_slot});
};

/// Generated RSC struct 'refrain::server::submods::broadcast_config'.
template <> struct custom_traits<::refrain::server::submods::broadcast_config> {
    static constexpr std::string_view type_name = "refrain::server::submods::broadcast_config";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"world_time_interval_ticks", &::refrain::server::submods::broadcast_config::world_time_interval_ticks});
};

/// Generated RSC struct 'refrain::server::submods::chunks_config'.
template <> struct custom_traits<::refrain::server::submods::chunks_config> {
    static constexpr std::string_view type_name = "refrain::server::submods::chunks_config";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"tick_interval", &::refrain::server::submods::chunks_config::tick_interval});
};

/// Generated RSC struct 'refrain::server::submods::commands_config'.
template <> struct custom_traits<::refrain::server::submods::commands_config> {
    static constexpr std::string_view type_name = "refrain::server::submods::commands_config";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"bridge", &::refrain::server::submods::commands_config::bridge});
};

/// Generated RIDL struct 'refrain::services::data_packs::pack_source'.
template <> struct custom_traits<::refrain::services::data_packs::pack_source> {
    static constexpr std::string_view type_name = "refrain::services::data_packs::pack_source";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"path", &::refrain::services::data_packs::pack_source::path},
        refrain::reflect::custom_field{"kind", &::refrain::services::data_packs::pack_source::kind},
        refrain::reflect::custom_field{"pack_format", &::refrain::services::data_packs::pack_source::pack_format});
};

/// Generated RIDL struct 'refrain::services::data_packs::pack_info'.
template <> struct custom_traits<::refrain::services::data_packs::pack_info> {
    static constexpr std::string_view type_name = "refrain::services::data_packs::pack_info";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"pack", &::refrain::services::data_packs::pack_info::pack},
        refrain::reflect::custom_field{"id", &::refrain::services::data_packs::pack_info::id},
        refrain::reflect::custom_field{"version", &::refrain::services::data_packs::pack_info::version},
        refrain::reflect::custom_field{"pack_format", &::refrain::services::data_packs::pack_info::pack_format},
        refrain::reflect::custom_field{"file_count", &::refrain::services::data_packs::pack_info::file_count});
};

/// Generated RIDL struct 'refrain::services::mod_loader::mod_loader_capabilities'.
template <> struct custom_traits<::refrain::services::mod_loader::mod_loader_capabilities> {
    static constexpr std::string_view type_name = "refrain::services::mod_loader::mod_loader_capabilities";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"loader_id", &::refrain::services::mod_loader::mod_loader_capabilities::loader_id},
        refrain::reflect::custom_field{"abi_major", &::refrain::services::mod_loader::mod_loader_capabilities::abi_major},
        refrain::reflect::custom_field{"unload", &::refrain::services::mod_loader::mod_loader_capabilities::unload},
        refrain::reflect::custom_field{"sandboxed", &::refrain::services::mod_loader::mod_loader_capabilities::sandboxed},
        refrain::reflect::custom_field{"supports_hot_install", &::refrain::services::mod_loader::mod_loader_capabilities::supports_hot_install},
        refrain::reflect::custom_field{"provider", &::refrain::services::mod_loader::mod_loader_capabilities::provider});
};

/// Generated RIDL struct 'refrain::services::mod_loader::mod_entry_manifest'.
template <> struct custom_traits<::refrain::services::mod_loader::mod_entry_manifest> {
    static constexpr std::string_view type_name = "refrain::services::mod_loader::mod_entry_manifest";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"mod_id", &::refrain::services::mod_loader::mod_entry_manifest::mod_id},
        refrain::reflect::custom_field{"version", &::refrain::services::mod_loader::mod_entry_manifest::version},
        refrain::reflect::custom_field{"abi", &::refrain::services::mod_loader::mod_entry_manifest::abi},
        refrain::reflect::custom_field{"side", &::refrain::services::mod_loader::mod_entry_manifest::side},
        refrain::reflect::custom_field{"loader", &::refrain::services::mod_loader::mod_entry_manifest::loader},
        refrain::reflect::custom_field{"package_root", &::refrain::services::mod_loader::mod_entry_manifest::package_root},
        refrain::reflect::custom_field{"native_path", &::refrain::services::mod_loader::mod_entry_manifest::native_path},
        refrain::reflect::custom_field{"wasm_path", &::refrain::services::mod_loader::mod_entry_manifest::wasm_path},
        refrain::reflect::custom_field{"symbol", &::refrain::services::mod_loader::mod_entry_manifest::symbol},
        refrain::reflect::custom_field{"activate_code", &::refrain::services::mod_loader::mod_entry_manifest::activate_code});
};

/// Generated RIDL struct 'refrain::services::mod_loader::mod_load_request'.
template <> struct custom_traits<::refrain::services::mod_loader::mod_load_request> {
    static constexpr std::string_view type_name = "refrain::services::mod_loader::mod_load_request";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"manifest", &::refrain::services::mod_loader::mod_load_request::manifest});
};

/// Generated RIDL struct 'refrain::services::net_protocol::protocol_descriptor'.
template <> struct custom_traits<::refrain::services::net_protocol::protocol_descriptor> {
    static constexpr std::string_view type_name = "refrain::services::net_protocol::protocol_descriptor";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"edition", &::refrain::services::net_protocol::protocol_descriptor::edition},
        refrain::reflect::custom_field{"family", &::refrain::services::net_protocol::protocol_descriptor::family},
        refrain::reflect::custom_field{"canonical_version", &::refrain::services::net_protocol::protocol_descriptor::canonical_version},
        refrain::reflect::custom_field{"accepted_versions", &::refrain::services::net_protocol::protocol_descriptor::accepted_versions},
        refrain::reflect::custom_field{"transport_protocol", &::refrain::services::net_protocol::protocol_descriptor::transport_protocol},
        refrain::reflect::custom_field{"requires_stream", &::refrain::services::net_protocol::protocol_descriptor::requires_stream},
        refrain::reflect::custom_field{"capabilities", &::refrain::services::net_protocol::protocol_descriptor::capabilities});
};

/// Generated RIDL struct 'refrain::services::net_protocol::frame_chunk'.
template <> struct custom_traits<::refrain::services::net_protocol::frame_chunk> {
    static constexpr std::string_view type_name = "refrain::services::net_protocol::frame_chunk";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"data", &::refrain::services::net_protocol::frame_chunk::data});
};

/// Generated RIDL struct 'refrain::services::net_protocol::decoded_packet'.
template <> struct custom_traits<::refrain::services::net_protocol::decoded_packet> {
    static constexpr std::string_view type_name = "refrain::services::net_protocol::decoded_packet";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"header", &::refrain::services::net_protocol::decoded_packet::header},
        refrain::reflect::custom_field{"packet", &::refrain::services::net_protocol::decoded_packet::packet});
};

/// Generated RIDL struct 'refrain::services::net_protocol::protocol_version'.
template <> struct custom_traits<::refrain::services::net_protocol::protocol_version> {
    static constexpr std::string_view type_name = "refrain::services::net_protocol::protocol_version";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"protocol", &::refrain::services::net_protocol::protocol_version::protocol},
        refrain::reflect::custom_field{"name", &::refrain::services::net_protocol::protocol_version::name});
};

/// Generated RIDL struct 'refrain::services::net_protocol::frame_header'.
template <> struct custom_traits<::refrain::services::net_protocol::frame_header> {
    static constexpr std::string_view type_name = "refrain::services::net_protocol::frame_header";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"length", &::refrain::services::net_protocol::frame_header::length},
        refrain::reflect::custom_field{"uncompressed_length", &::refrain::services::net_protocol::frame_header::uncompressed_length});
};

/// Generated RIDL struct 'refrain::services::net_protocol::packet_view'.
template <> struct custom_traits<::refrain::services::net_protocol::packet_view> {
    static constexpr std::string_view type_name = "refrain::services::net_protocol::packet_view";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"packet_id", &::refrain::services::net_protocol::packet_view::packet_id},
        refrain::reflect::custom_field{"payload", &::refrain::services::net_protocol::packet_view::payload});
};

/// Generated RIDL struct 'refrain::services::net_protocol::encoded_packet'.
template <> struct custom_traits<::refrain::services::net_protocol::encoded_packet> {
    static constexpr std::string_view type_name = "refrain::services::net_protocol::encoded_packet";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"data", &::refrain::services::net_protocol::encoded_packet::data});
};

/// Generated RIDL struct 'refrain::services::net_protocol::connection_ref'.
template <> struct custom_traits<::refrain::services::net_protocol::connection_ref> {
    static constexpr std::string_view type_name = "refrain::services::net_protocol::connection_ref";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"connection", &::refrain::services::net_protocol::connection_ref::connection});
};

/// Generated RIDL struct 'refrain::services::net_session::session_profile'.
template <> struct custom_traits<::refrain::services::net_session::session_profile> {
    static constexpr std::string_view type_name = "refrain::services::net_session::session_profile";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::services::net_session::session_profile::id},
        refrain::reflect::custom_field{"name", &::refrain::services::net_session::session_profile::name},
        refrain::reflect::custom_field{"properties", &::refrain::services::net_session::session_profile::properties});
};

/// Generated RIDL struct 'refrain::services::net_session::menu_click_result'.
template <> struct custom_traits<::refrain::services::net_session::menu_click_result> {
    static constexpr std::string_view type_name = "refrain::services::net_session::menu_click_result";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"slot", &::refrain::services::net_session::menu_click_result::slot},
        refrain::reflect::custom_field{"button", &::refrain::services::net_session::menu_click_result::button},
        refrain::reflect::custom_field{"accepted", &::refrain::services::net_session::menu_click_result::accepted},
        refrain::reflect::custom_field{"slot_count", &::refrain::services::net_session::menu_click_result::slot_count},
        refrain::reflect::custom_field{"slot_item", &::refrain::services::net_session::menu_click_result::slot_item},
        refrain::reflect::custom_field{"carried_count", &::refrain::services::net_session::menu_click_result::carried_count},
        refrain::reflect::custom_field{"carried_item", &::refrain::services::net_session::menu_click_result::carried_item});
};

/// Generated RIDL struct 'refrain::services::net_translator::translator_descriptor'.
template <> struct custom_traits<::refrain::services::net_translator::translator_descriptor> {
    static constexpr std::string_view type_name = "refrain::services::net_translator::translator_descriptor";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"name", &::refrain::services::net_translator::translator_descriptor::name},
        refrain::reflect::custom_field{"source_family", &::refrain::services::net_translator::translator_descriptor::source_family},
        refrain::reflect::custom_field{"target_family", &::refrain::services::net_translator::translator_descriptor::target_family},
        refrain::reflect::custom_field{"capabilities", &::refrain::services::net_translator::translator_descriptor::capabilities});
};

/// Generated RIDL struct 'refrain::services::net_translator::translation_request'.
template <> struct custom_traits<::refrain::services::net_translator::translation_request> {
    static constexpr std::string_view type_name = "refrain::services::net_translator::translation_request";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"connection", &::refrain::services::net_translator::translation_request::connection},
        refrain::reflect::custom_field{"source_protocol", &::refrain::services::net_translator::translation_request::source_protocol},
        refrain::reflect::custom_field{"target_protocol", &::refrain::services::net_translator::translation_request::target_protocol},
        refrain::reflect::custom_field{"packet_id", &::refrain::services::net_translator::translation_request::packet_id},
        refrain::reflect::custom_field{"payload", &::refrain::services::net_translator::translation_request::payload});
};

/// Generated RIDL struct 'refrain::services::net_translator::translation_result'.
template <> struct custom_traits<::refrain::services::net_translator::translation_result> {
    static constexpr std::string_view type_name = "refrain::services::net_translator::translation_result";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"packet_id", &::refrain::services::net_translator::translation_result::packet_id},
        refrain::reflect::custom_field{"payload", &::refrain::services::net_translator::translation_result::payload});
};

/// Generated RIDL struct 'refrain::services::permissions::permission_context_entry'.
template <> struct custom_traits<::refrain::services::permissions::permission_context_entry> {
    static constexpr std::string_view type_name = "refrain::services::permissions::permission_context_entry";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"key", &::refrain::services::permissions::permission_context_entry::key},
        refrain::reflect::custom_field{"value", &::refrain::services::permissions::permission_context_entry::value});
};

/// Generated RIDL struct 'refrain::services::permissions::permission_context'.
template <> struct custom_traits<::refrain::services::permissions::permission_context> {
    static constexpr std::string_view type_name = "refrain::services::permissions::permission_context";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"world", &::refrain::services::permissions::permission_context::world},
        refrain::reflect::custom_field{"gamemode", &::refrain::services::permissions::permission_context::gamemode},
        refrain::reflect::custom_field{"extra", &::refrain::services::permissions::permission_context::extra});
};

/// Generated RIDL struct 'refrain::services::permissions::subject_ref'.
template <> struct custom_traits<::refrain::services::permissions::subject_ref> {
    static constexpr std::string_view type_name = "refrain::services::permissions::subject_ref";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"kind", &::refrain::services::permissions::subject_ref::kind},
        refrain::reflect::custom_field{"id", &::refrain::services::permissions::subject_ref::id},
        refrain::reflect::custom_field{"profile_name", &::refrain::services::permissions::subject_ref::profile_name});
};

/// Generated RIDL struct 'refrain::services::permissions::permission_query'.
template <> struct custom_traits<::refrain::services::permissions::permission_query> {
    static constexpr std::string_view type_name = "refrain::services::permissions::permission_query";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"subject", &::refrain::services::permissions::permission_query::subject},
        refrain::reflect::custom_field{"node", &::refrain::services::permissions::permission_query::node},
        refrain::reflect::custom_field{"context", &::refrain::services::permissions::permission_query::context},
        refrain::reflect::custom_field{"op_level", &::refrain::services::permissions::permission_query::op_level});
};

/// Generated RIDL struct 'refrain::services::runtime::runtime_config'.
template <> struct custom_traits<::refrain::services::runtime::runtime_config> {
    static constexpr std::string_view type_name = "refrain::services::runtime::runtime_config";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"world_path", &::refrain::services::runtime::runtime_config::world_path},
        refrain::reflect::custom_field{"ticks", &::refrain::services::runtime::runtime_config::ticks},
        refrain::reflect::custom_field{"command_file", &::refrain::services::runtime::runtime_config::command_file},
        refrain::reflect::custom_field{"script_file", &::refrain::services::runtime::runtime_config::script_file},
        refrain::reflect::custom_field{"hash_every", &::refrain::services::runtime::runtime_config::hash_every},
        refrain::reflect::custom_field{"world_zstd_level", &::refrain::services::runtime::runtime_config::world_zstd_level},
        refrain::reflect::custom_field{"zstd_near_level", &::refrain::services::runtime::runtime_config::zstd_near_level},
        refrain::reflect::custom_field{"zstd_mid_level", &::refrain::services::runtime::runtime_config::zstd_mid_level},
        refrain::reflect::custom_field{"zstd_far_level", &::refrain::services::runtime::runtime_config::zstd_far_level},
        refrain::reflect::custom_field{"zstd_near_radius", &::refrain::services::runtime::runtime_config::zstd_near_radius},
        refrain::reflect::custom_field{"zstd_mid_radius", &::refrain::services::runtime::runtime_config::zstd_mid_radius},
        refrain::reflect::custom_field{"watchdog_timeout_ms", &::refrain::services::runtime::runtime_config::watchdog_timeout_ms},
        refrain::reflect::custom_field{"autosave_interval_ticks", &::refrain::services::runtime::runtime_config::autosave_interval_ticks},
        refrain::reflect::custom_field{"compact_interval_ticks", &::refrain::services::runtime::runtime_config::compact_interval_ticks},
        refrain::reflect::custom_field{"compact_min_bytes", &::refrain::services::runtime::runtime_config::compact_min_bytes},
        refrain::reflect::custom_field{"compact_garbage_percent", &::refrain::services::runtime::runtime_config::compact_garbage_percent},
        refrain::reflect::custom_field{"store_compact_interval_ticks", &::refrain::services::runtime::runtime_config::store_compact_interval_ticks},
        refrain::reflect::custom_field{"content_store", &::refrain::services::runtime::runtime_config::content_store},
        refrain::reflect::custom_field{"content_gc_apply", &::refrain::services::runtime::runtime_config::content_gc_apply},
        refrain::reflect::custom_field{"content_gc_keep_days", &::refrain::services::runtime::runtime_config::content_gc_keep_days},
        refrain::reflect::custom_field{"content_gc_budget_ms", &::refrain::services::runtime::runtime_config::content_gc_budget_ms},
        refrain::reflect::custom_field{"content_gc_interval_ticks", &::refrain::services::runtime::runtime_config::content_gc_interval_ticks},
        refrain::reflect::custom_field{"config_dir", &::refrain::services::runtime::runtime_config::config_dir});
};

/// Generated RIDL struct 'refrain::services::script_host::script_call_request'.
template <> struct custom_traits<::refrain::services::script_host::script_call_request> {
    static constexpr std::string_view type_name = "refrain::services::script_host::script_call_request";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"callback", &::refrain::services::script_host::script_call_request::callback},
        refrain::reflect::custom_field{"arguments", &::refrain::services::script_host::script_call_request::arguments},
        refrain::reflect::custom_field{"loader", &::refrain::services::script_host::script_call_request::loader});
};

/// Generated RIDL struct 'refrain::services::script_host::script_call_result'.
template <> struct custom_traits<::refrain::services::script_host::script_call_result> {
    static constexpr std::string_view type_name = "refrain::services::script_host::script_call_result";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"value", &::refrain::services::script_host::script_call_result::value});
};

/// Generated RIDL struct 'refrain::services::session_lifecycle::player_info'.
template <> struct custom_traits<::refrain::services::session_lifecycle::player_info> {
    static constexpr std::string_view type_name = "refrain::services::session_lifecycle::player_info";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"connection", &::refrain::services::session_lifecycle::player_info::connection},
        refrain::reflect::custom_field{"name", &::refrain::services::session_lifecycle::player_info::name},
        refrain::reflect::custom_field{"world", &::refrain::services::session_lifecycle::player_info::world});
};

/// Generated RIDL struct 'refrain::services::session_status::status_request'.
template <> struct custom_traits<::refrain::services::session_status::status_request> {
    static constexpr std::string_view type_name = "refrain::services::session_status::status_request";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"protocol", &::refrain::services::session_status::status_request::protocol},
        refrain::reflect::custom_field{"host", &::refrain::services::session_status::status_request::host},
        refrain::reflect::custom_field{"port", &::refrain::services::session_status::status_request::port},
        refrain::reflect::custom_field{"online_players", &::refrain::services::session_status::status_request::online_players});
};

/// Generated RIDL struct 'refrain::services::session_status::status_view'.
template <> struct custom_traits<::refrain::services::session_status::status_view> {
    static constexpr std::string_view type_name = "refrain::services::session_status::status_view";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"description", &::refrain::services::session_status::status_view::description},
        refrain::reflect::custom_field{"online_players", &::refrain::services::session_status::status_view::online_players},
        refrain::reflect::custom_field{"max_players", &::refrain::services::session_status::status_view::max_players});
};

/// Generated RIDL struct 'refrain::services::session_tab::tab_request'.
template <> struct custom_traits<::refrain::services::session_tab::tab_request> {
    static constexpr std::string_view type_name = "refrain::services::session_tab::tab_request";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"connection", &::refrain::services::session_tab::tab_request::connection},
        refrain::reflect::custom_field{"player_name", &::refrain::services::session_tab::tab_request::player_name});
};

/// Generated RIDL struct 'refrain::services::session_tab::tab_view'.
template <> struct custom_traits<::refrain::services::session_tab::tab_view> {
    static constexpr std::string_view type_name = "refrain::services::session_tab::tab_view";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"header", &::refrain::services::session_tab::tab_view::header},
        refrain::reflect::custom_field{"footer", &::refrain::services::session_tab::tab_view::footer});
};

/// Generated RIDL struct 'refrain::services::sim::sim_config'.
template <> struct custom_traits<::refrain::services::sim::sim_config> {
    static constexpr std::string_view type_name = "refrain::services::sim::sim_config";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"storage", &::refrain::services::sim::sim_config::storage},
        refrain::reflect::custom_field{"seed", &::refrain::services::sim::sim_config::seed});
};

/// Generated RIDL struct 'refrain::services::sim::sim_capabilities'.
template <> struct custom_traits<::refrain::services::sim::sim_capabilities> {
    static constexpr std::string_view type_name = "refrain::services::sim::sim_capabilities";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"in_process_aggregate", &::refrain::services::sim::sim_capabilities::in_process_aggregate});
};

/// Generated RIDL struct 'refrain::services::sim::sim_aggregate'.
template <> struct custom_traits<::refrain::services::sim::sim_aggregate> {
    static constexpr std::string_view type_name = "refrain::services::sim::sim_aggregate";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"aggregate", &::refrain::services::sim::sim_aggregate::aggregate},
        refrain::reflect::custom_field{"layout", &::refrain::services::sim::sim_aggregate::layout});
};

/// Generated RIDL struct 'refrain::services::sim::player_info'.
template <> struct custom_traits<::refrain::services::sim::player_info> {
    static constexpr std::string_view type_name = "refrain::services::sim::player_info";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"connection", &::refrain::services::sim::player_info::connection},
        refrain::reflect::custom_field{"profile_id", &::refrain::services::sim::player_info::profile_id},
        refrain::reflect::custom_field{"name", &::refrain::services::sim::player_info::name},
        refrain::reflect::custom_field{"world", &::refrain::services::sim::player_info::world},
        refrain::reflect::custom_field{"entity_id", &::refrain::services::sim::player_info::entity_id},
        refrain::reflect::custom_field{"x", &::refrain::services::sim::player_info::x},
        refrain::reflect::custom_field{"y", &::refrain::services::sim::player_info::y},
        refrain::reflect::custom_field{"z", &::refrain::services::sim::player_info::z},
        refrain::reflect::custom_field{"yaw", &::refrain::services::sim::player_info::yaw},
        refrain::reflect::custom_field{"pitch", &::refrain::services::sim::player_info::pitch},
        refrain::reflect::custom_field{"on_ground", &::refrain::services::sim::player_info::on_ground},
        refrain::reflect::custom_field{"game_mode", &::refrain::services::sim::player_info::game_mode},
        refrain::reflect::custom_field{"health", &::refrain::services::sim::player_info::health},
        refrain::reflect::custom_field{"view_distance", &::refrain::services::sim::player_info::view_distance},
        refrain::reflect::custom_field{"client_driven", &::refrain::services::sim::player_info::client_driven},
        refrain::reflect::custom_field{"dead", &::refrain::services::sim::player_info::dead},
        refrain::reflect::custom_field{"food_level", &::refrain::services::sim::player_info::food_level},
        refrain::reflect::custom_field{"saturation", &::refrain::services::sim::player_info::saturation},
        refrain::reflect::custom_field{"experience_progress", &::refrain::services::sim::player_info::experience_progress},
        refrain::reflect::custom_field{"experience_level", &::refrain::services::sim::player_info::experience_level},
        refrain::reflect::custom_field{"total_experience", &::refrain::services::sim::player_info::total_experience},
        refrain::reflect::custom_field{"last_attacker", &::refrain::services::sim::player_info::last_attacker},
        refrain::reflect::custom_field{"last_damage", &::refrain::services::sim::player_info::last_damage},
        refrain::reflect::custom_field{"selected_slot", &::refrain::services::sim::player_info::selected_slot});
};

/// Generated RIDL struct 'refrain::services::sim::player_registration'.
template <> struct custom_traits<::refrain::services::sim::player_registration> {
    static constexpr std::string_view type_name = "refrain::services::sim::player_registration";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"connection", &::refrain::services::sim::player_registration::connection},
        refrain::reflect::custom_field{"profile_id", &::refrain::services::sim::player_registration::profile_id},
        refrain::reflect::custom_field{"name", &::refrain::services::sim::player_registration::name},
        refrain::reflect::custom_field{"world", &::refrain::services::sim::player_registration::world},
        refrain::reflect::custom_field{"x", &::refrain::services::sim::player_registration::x},
        refrain::reflect::custom_field{"y", &::refrain::services::sim::player_registration::y},
        refrain::reflect::custom_field{"z", &::refrain::services::sim::player_registration::z},
        refrain::reflect::custom_field{"game_mode", &::refrain::services::sim::player_registration::game_mode},
        refrain::reflect::custom_field{"inventory_slots", &::refrain::services::sim::player_registration::inventory_slots},
        refrain::reflect::custom_field{"client_driven", &::refrain::services::sim::player_registration::client_driven});
};

/// Generated RIDL struct 'refrain::services::sim::item_rule'.
template <> struct custom_traits<::refrain::services::sim::item_rule> {
    static constexpr std::string_view type_name = "refrain::services::sim::item_rule";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"name", &::refrain::services::sim::item_rule::name},
        refrain::reflect::custom_field{"max_stack_size", &::refrain::services::sim::item_rule::max_stack_size},
        refrain::reflect::custom_field{"max_damage", &::refrain::services::sim::item_rule::max_damage});
};

/// Generated RIDL struct 'refrain::services::sim::player_move_result'.
template <> struct custom_traits<::refrain::services::sim::player_move_result> {
    static constexpr std::string_view type_name = "refrain::services::sim::player_move_result";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"corrected", &::refrain::services::sim::player_move_result::corrected},
        refrain::reflect::custom_field{"x", &::refrain::services::sim::player_move_result::x},
        refrain::reflect::custom_field{"y", &::refrain::services::sim::player_move_result::y},
        refrain::reflect::custom_field{"z", &::refrain::services::sim::player_move_result::z},
        refrain::reflect::custom_field{"yaw", &::refrain::services::sim::player_move_result::yaw},
        refrain::reflect::custom_field{"pitch", &::refrain::services::sim::player_move_result::pitch},
        refrain::reflect::custom_field{"view_distance", &::refrain::services::sim::player_move_result::view_distance});
};

/// Generated RIDL struct 'refrain::services::sim::entity_info'.
template <> struct custom_traits<::refrain::services::sim::entity_info> {
    static constexpr std::string_view type_name = "refrain::services::sim::entity_info";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::services::sim::entity_info::id},
        refrain::reflect::custom_field{"type", &::refrain::services::sim::entity_info::type},
        refrain::reflect::custom_field{"x", &::refrain::services::sim::entity_info::x},
        refrain::reflect::custom_field{"y", &::refrain::services::sim::entity_info::y},
        refrain::reflect::custom_field{"z", &::refrain::services::sim::entity_info::z});
};

/// Generated RIDL struct 'refrain::services::sim::light_section_change'.
template <> struct custom_traits<::refrain::services::sim::light_section_change> {
    static constexpr std::string_view type_name = "refrain::services::sim::light_section_change";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"pos", &::refrain::services::sim::light_section_change::pos},
        refrain::reflect::custom_field{"section_y", &::refrain::services::sim::light_section_change::section_y});
};

/// Generated RIDL struct 'refrain::services::sim::block_edit_batch'.
template <> struct custom_traits<::refrain::services::sim::block_edit_batch> {
    static constexpr std::string_view type_name = "refrain::services::sim::block_edit_batch";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"entries", &::refrain::services::sim::block_edit_batch::entries});
};

/// Generated RIDL struct 'refrain::services::sim::light_change_batch'.
template <> struct custom_traits<::refrain::services::sim::light_change_batch> {
    static constexpr std::string_view type_name = "refrain::services::sim::light_change_batch";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"entries", &::refrain::services::sim::light_change_batch::entries});
};

/// Generated RIDL struct 'refrain::services::sim::inventory_enchantment'.
template <> struct custom_traits<::refrain::services::sim::inventory_enchantment> {
    static constexpr std::string_view type_name = "refrain::services::sim::inventory_enchantment";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"name", &::refrain::services::sim::inventory_enchantment::name},
        refrain::reflect::custom_field{"level", &::refrain::services::sim::inventory_enchantment::level});
};

/// Generated RIDL struct 'refrain::services::sim::inventory_item'.
template <> struct custom_traits<::refrain::services::sim::inventory_item> {
    static constexpr std::string_view type_name = "refrain::services::sim::inventory_item";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"item", &::refrain::services::sim::inventory_item::item},
        refrain::reflect::custom_field{"count", &::refrain::services::sim::inventory_item::count},
        refrain::reflect::custom_field{"damage", &::refrain::services::sim::inventory_item::damage},
        refrain::reflect::custom_field{"custom_name", &::refrain::services::sim::inventory_item::custom_name},
        refrain::reflect::custom_field{"enchantments", &::refrain::services::sim::inventory_item::enchantments});
};

/// Generated RIDL struct 'refrain::services::storage::world_open_config'.
template <> struct custom_traits<::refrain::services::storage::world_open_config> {
    static constexpr std::string_view type_name = "refrain::services::storage::world_open_config";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"world_path", &::refrain::services::storage::world_open_config::world_path},
        refrain::reflect::custom_field{"gamepack_id", &::refrain::services::storage::world_open_config::gamepack_id},
        refrain::reflect::custom_field{"flags", &::refrain::services::storage::world_open_config::flags});
};

/// Generated RIDL struct 'refrain::services::storage::storage_handle'.
template <> struct custom_traits<::refrain::services::storage::storage_handle> {
    static constexpr std::string_view type_name = "refrain::services::storage::storage_handle";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"world", &::refrain::services::storage::storage_handle::world},
        refrain::reflect::custom_field{"owner", &::refrain::services::storage::storage_handle::owner},
        refrain::reflect::custom_field{"store_token", &::refrain::services::storage::storage_handle::store_token});
};

/// Generated RIDL struct 'refrain::services::storage::chunk_key'.
template <> struct custom_traits<::refrain::services::storage::chunk_key> {
    static constexpr std::string_view type_name = "refrain::services::storage::chunk_key";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"pos", &::refrain::services::storage::chunk_key::pos},
        refrain::reflect::custom_field{"format_version", &::refrain::services::storage::chunk_key::format_version});
};

/// Generated RIDL struct 'refrain::services::storage::chunk_read_result'.
template <> struct custom_traits<::refrain::services::storage::chunk_read_result> {
    static constexpr std::string_view type_name = "refrain::services::storage::chunk_read_result";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"bytes_read", &::refrain::services::storage::chunk_read_result::bytes_read},
        refrain::reflect::custom_field{"format_version", &::refrain::services::storage::chunk_read_result::format_version},
        refrain::reflect::custom_field{"record_version", &::refrain::services::storage::chunk_read_result::record_version});
};

/// Generated RIDL struct 'refrain::services::storage::in_process_store'.
template <> struct custom_traits<::refrain::services::storage::in_process_store> {
    static constexpr std::string_view type_name = "refrain::services::storage::in_process_store";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"store", &::refrain::services::storage::in_process_store::store},
        refrain::reflect::custom_field{"layout", &::refrain::services::storage::in_process_store::layout});
};

/// Generated RIDL struct 'refrain::services::storage::storage_capabilities'.
template <> struct custom_traits<::refrain::services::storage::storage_capabilities> {
    static constexpr std::string_view type_name = "refrain::services::storage::storage_capabilities";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"in_process_store", &::refrain::services::storage::storage_capabilities::in_process_store});
};

/// Generated RIDL struct 'refrain::services::transport::transport_endpoint'.
template <> struct custom_traits<::refrain::services::transport::transport_endpoint> {
    static constexpr std::string_view type_name = "refrain::services::transport::transport_endpoint";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"host", &::refrain::services::transport::transport_endpoint::host},
        refrain::reflect::custom_field{"port", &::refrain::services::transport::transport_endpoint::port});
};

/// Generated RIDL struct 'refrain::services::transport::transport_descriptor'.
template <> struct custom_traits<::refrain::services::transport::transport_descriptor> {
    static constexpr std::string_view type_name = "refrain::services::transport::transport_descriptor";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"provider", &::refrain::services::transport::transport_descriptor::provider},
        refrain::reflect::custom_field{"protocol", &::refrain::services::transport::transport_descriptor::protocol},
        refrain::reflect::custom_field{"reliable", &::refrain::services::transport::transport_descriptor::reliable},
        refrain::reflect::custom_field{"ordered", &::refrain::services::transport::transport_descriptor::ordered},
        refrain::reflect::custom_field{"message_oriented", &::refrain::services::transport::transport_descriptor::message_oriented},
        refrain::reflect::custom_field{"mtu", &::refrain::services::transport::transport_descriptor::mtu},
        refrain::reflect::custom_field{"backpressure", &::refrain::services::transport::transport_descriptor::backpressure});
};

/// Generated RIDL struct 'refrain::services::transport::transport_event'.
template <> struct custom_traits<::refrain::services::transport::transport_event> {
    static constexpr std::string_view type_name = "refrain::services::transport::transport_event";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"kind", &::refrain::services::transport::transport_event::kind},
        refrain::reflect::custom_field{"connection", &::refrain::services::transport::transport_event::connection},
        refrain::reflect::custom_field{"data", &::refrain::services::transport::transport_event::data},
        refrain::reflect::custom_field{"error", &::refrain::services::transport::transport_event::error});
};

/// Generated RIDL struct 'refrain::services::world::world_config'.
template <> struct custom_traits<::refrain::services::world::world_config> {
    static constexpr std::string_view type_name = "refrain::services::world::world_config";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"storage", &::refrain::services::world::world_config::storage},
        refrain::reflect::custom_field{"seed", &::refrain::services::world::world_config::seed},
        refrain::reflect::custom_field{"aggregate", &::refrain::services::world::world_config::aggregate});
};

/// Generated RIDL struct 'refrain::services::world::world_capabilities'.
template <> struct custom_traits<::refrain::services::world::world_capabilities> {
    static constexpr std::string_view type_name = "refrain::services::world::world_capabilities";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"in_process_world", &::refrain::services::world::world_capabilities::in_process_world});
};

/// Generated RIDL struct 'refrain::services::world::level_info'.
template <> struct custom_traits<::refrain::services::world::level_info> {
    static constexpr std::string_view type_name = "refrain::services::world::level_info";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"data_version", &::refrain::services::world::level_info::data_version},
        refrain::reflect::custom_field{"seed", &::refrain::services::world::level_info::seed},
        refrain::reflect::custom_field{"spawn_x", &::refrain::services::world::level_info::spawn_x},
        refrain::reflect::custom_field{"spawn_y", &::refrain::services::world::level_info::spawn_y},
        refrain::reflect::custom_field{"spawn_z", &::refrain::services::world::level_info::spawn_z},
        refrain::reflect::custom_field{"time", &::refrain::services::world::level_info::time},
        refrain::reflect::custom_field{"level_name", &::refrain::services::world::level_info::level_name},
        refrain::reflect::custom_field{"game_mode", &::refrain::services::world::level_info::game_mode},
        refrain::reflect::custom_field{"hardcore", &::refrain::services::world::level_info::hardcore},
        refrain::reflect::custom_field{"difficulty", &::refrain::services::world::level_info::difficulty},
        refrain::reflect::custom_field{"difficulty_locked", &::refrain::services::world::level_info::difficulty_locked});
};

/// Generated RIDL struct 'refrain::services::world::level_projection'.
template <> struct custom_traits<::refrain::services::world::level_projection> {
    static constexpr std::string_view type_name = "refrain::services::world::level_projection";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"level", &::refrain::services::world::level_projection::level},
        refrain::reflect::custom_field{"has_chunks", &::refrain::services::world::level_projection::has_chunks});
};

/// Generated RIDL struct 'refrain::services::world::zstd_policy'.
template <> struct custom_traits<::refrain::services::world::zstd_policy> {
    static constexpr std::string_view type_name = "refrain::services::world::zstd_policy";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"near_level", &::refrain::services::world::zstd_policy::near_level},
        refrain::reflect::custom_field{"mid_level", &::refrain::services::world::zstd_policy::mid_level},
        refrain::reflect::custom_field{"far_level", &::refrain::services::world::zstd_policy::far_level},
        refrain::reflect::custom_field{"near_radius", &::refrain::services::world::zstd_policy::near_radius},
        refrain::reflect::custom_field{"mid_radius", &::refrain::services::world::zstd_policy::mid_radius});
};

/// Generated RIDL struct 'refrain::services::world::spawn_check'.
template <> struct custom_traits<::refrain::services::world::spawn_check> {
    static constexpr std::string_view type_name = "refrain::services::world::spawn_check";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"stored", &::refrain::services::world::spawn_check::stored},
        refrain::reflect::custom_field{"free", &::refrain::services::world::spawn_check::free});
};

/// Generated RIDL struct 'refrain::services::world::surface_spawn'.
template <> struct custom_traits<::refrain::services::world::surface_spawn> {
    static constexpr std::string_view type_name = "refrain::services::world::surface_spawn";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"found", &::refrain::services::world::surface_spawn::found},
        refrain::reflect::custom_field{"x", &::refrain::services::world::surface_spawn::x},
        refrain::reflect::custom_field{"y", &::refrain::services::world::surface_spawn::y},
        refrain::reflect::custom_field{"z", &::refrain::services::world::surface_spawn::z});
};

/// Generated RIDL struct 'refrain::services::world::resident_column'.
template <> struct custom_traits<::refrain::services::world::resident_column> {
    static constexpr std::string_view type_name = "refrain::services::world::resident_column";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"pos", &::refrain::services::world::resident_column::pos},
        refrain::reflect::custom_field{"dirty", &::refrain::services::world::resident_column::dirty});
};

/// Generated RIDL struct 'refrain::services::world::chunk_payload'.
template <> struct custom_traits<::refrain::services::world::chunk_payload> {
    static constexpr std::string_view type_name = "refrain::services::world::chunk_payload";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"pos", &::refrain::services::world::chunk_payload::pos},
        refrain::reflect::custom_field{"revision", &::refrain::services::world::chunk_payload::revision},
        refrain::reflect::custom_field{"dirty", &::refrain::services::world::chunk_payload::dirty},
        refrain::reflect::custom_field{"payload", &::refrain::services::world::chunk_payload::payload});
};

/// Generated RIDL struct 'refrain::services::world::snapshot_payload'.
template <> struct custom_traits<::refrain::services::world::snapshot_payload> {
    static constexpr std::string_view type_name = "refrain::services::world::snapshot_payload";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"pos", &::refrain::services::world::snapshot_payload::pos},
        refrain::reflect::custom_field{"revision", &::refrain::services::world::snapshot_payload::revision},
        refrain::reflect::custom_field{"zstd_level", &::refrain::services::world::snapshot_payload::zstd_level},
        refrain::reflect::custom_field{"payload", &::refrain::services::world::snapshot_payload::payload});
};

/// Generated RIDL struct 'refrain::services::world::snapshot_batch'.
template <> struct custom_traits<::refrain::services::world::snapshot_batch> {
    static constexpr std::string_view type_name = "refrain::services::world::snapshot_batch";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"entries", &::refrain::services::world::snapshot_batch::entries});
};

/// Generated RIDL struct 'refrain::services::world::snapshot_capture_entry'.
template <> struct custom_traits<::refrain::services::world::snapshot_capture_entry> {
    static constexpr std::string_view type_name = "refrain::services::world::snapshot_capture_entry";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"pos", &::refrain::services::world::snapshot_capture_entry::pos},
        refrain::reflect::custom_field{"revision", &::refrain::services::world::snapshot_capture_entry::revision},
        refrain::reflect::custom_field{"zstd_level", &::refrain::services::world::snapshot_capture_entry::zstd_level},
        refrain::reflect::custom_field{"token", &::refrain::services::world::snapshot_capture_entry::token});
};

/// Generated RIDL struct 'refrain::services::world::snapshot_capture_batch'.
template <> struct custom_traits<::refrain::services::world::snapshot_capture_batch> {
    static constexpr std::string_view type_name = "refrain::services::world::snapshot_capture_batch";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"entries", &::refrain::services::world::snapshot_capture_batch::entries});
};

/// Generated RIDL struct 'refrain::services::world::snapshot_encoded'.
template <> struct custom_traits<::refrain::services::world::snapshot_encoded> {
    static constexpr std::string_view type_name = "refrain::services::world::snapshot_encoded";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"payload", &::refrain::services::world::snapshot_encoded::payload});
};

/// Generated RIDL struct 'refrain::services::world::snapshot_ack'.
template <> struct custom_traits<::refrain::services::world::snapshot_ack> {
    static constexpr std::string_view type_name = "refrain::services::world::snapshot_ack";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"pos", &::refrain::services::world::snapshot_ack::pos},
        refrain::reflect::custom_field{"revision", &::refrain::services::world::snapshot_ack::revision});
};

/// Generated RIDL struct 'refrain::services::world::gameplay_settings'.
template <> struct custom_traits<::refrain::services::world::gameplay_settings> {
    static constexpr std::string_view type_name = "refrain::services::world::gameplay_settings";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"game_mode", &::refrain::services::world::gameplay_settings::game_mode},
        refrain::reflect::custom_field{"hardcore", &::refrain::services::world::gameplay_settings::hardcore},
        refrain::reflect::custom_field{"difficulty", &::refrain::services::world::gameplay_settings::difficulty},
        refrain::reflect::custom_field{"difficulty_locked", &::refrain::services::world::gameplay_settings::difficulty_locked});
};

/// Generated RIDL struct 'refrain::services::world::clock_state'.
template <> struct custom_traits<::refrain::services::world::clock_state> {
    static constexpr std::string_view type_name = "refrain::services::world::clock_state";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"game_time", &::refrain::services::world::clock_state::game_time},
        refrain::reflect::custom_field{"total_ticks", &::refrain::services::world::clock_state::total_ticks},
        refrain::reflect::custom_field{"partial_tick", &::refrain::services::world::clock_state::partial_tick},
        refrain::reflect::custom_field{"rate", &::refrain::services::world::clock_state::rate},
        refrain::reflect::custom_field{"paused", &::refrain::services::world::clock_state::paused},
        refrain::reflect::custom_field{"raining", &::refrain::services::world::clock_state::raining},
        refrain::reflect::custom_field{"thundering", &::refrain::services::world::clock_state::thundering},
        refrain::reflect::custom_field{"rain_time", &::refrain::services::world::clock_state::rain_time},
        refrain::reflect::custom_field{"thunder_time", &::refrain::services::world::clock_state::thunder_time},
        refrain::reflect::custom_field{"clear_weather_time", &::refrain::services::world::clock_state::clear_weather_time},
        refrain::reflect::custom_field{"rain_level", &::refrain::services::world::clock_state::rain_level},
        refrain::reflect::custom_field{"thunder_level", &::refrain::services::world::clock_state::thunder_level});
};

/// Generated RIDL struct 'refrain::services::world::item_rule'.
template <> struct custom_traits<::refrain::services::world::item_rule> {
    static constexpr std::string_view type_name = "refrain::services::world::item_rule";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"name", &::refrain::services::world::item_rule::name},
        refrain::reflect::custom_field{"max_stack_size", &::refrain::services::world::item_rule::max_stack_size},
        refrain::reflect::custom_field{"max_damage", &::refrain::services::world::item_rule::max_damage});
};

/// Generated RIDL struct 'refrain::services::world::object_store_stats'.
template <> struct custom_traits<::refrain::services::world::object_store_stats> {
    static constexpr std::string_view type_name = "refrain::services::world::object_store_stats";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"objects", &::refrain::services::world::object_store_stats::objects},
        refrain::reflect::custom_field{"segments", &::refrain::services::world::object_store_stats::segments},
        refrain::reflect::custom_field{"live_bytes", &::refrain::services::world::object_store_stats::live_bytes},
        refrain::reflect::custom_field{"garbage_bytes", &::refrain::services::world::object_store_stats::garbage_bytes});
};

/// Generated RIDL struct 'refrain::services::world::world_compact'.
template <> struct custom_traits<::refrain::services::world::world_compact> {
    static constexpr std::string_view type_name = "refrain::services::world::world_compact";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"objects", &::refrain::services::world::world_compact::objects},
        refrain::reflect::custom_field{"blobs", &::refrain::services::world::world_compact::blobs},
        refrain::reflect::custom_field{"repaired", &::refrain::services::world::world_compact::repaired});
};

/// Generated RIDL struct 'refrain::services::world::palette_maintenance_report'.
template <> struct custom_traits<::refrain::services::world::palette_maintenance_report> {
    static constexpr std::string_view type_name = "refrain::services::world::palette_maintenance_report";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"entries_before", &::refrain::services::world::palette_maintenance_report::entries_before},
        refrain::reflect::custom_field{"entries_after", &::refrain::services::world::palette_maintenance_report::entries_after},
        refrain::reflect::custom_field{"chunks", &::refrain::services::world::palette_maintenance_report::chunks},
        refrain::reflect::custom_field{"regions", &::refrain::services::world::palette_maintenance_report::regions},
        refrain::reflect::custom_field{"bytes_before", &::refrain::services::world::palette_maintenance_report::bytes_before},
        refrain::reflect::custom_field{"bytes_after", &::refrain::services::world::palette_maintenance_report::bytes_after},
        refrain::reflect::custom_field{"recovered", &::refrain::services::world::palette_maintenance_report::recovered});
};

/// Generated RIDL struct 'refrain::services::world_migration::world_migration_capabilities'.
template <> struct custom_traits<::refrain::services::world_migration::world_migration_capabilities> {
    static constexpr std::string_view type_name = "refrain::services::world_migration::world_migration_capabilities";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"min_version", &::refrain::services::world_migration::world_migration_capabilities::min_version},
        refrain::reflect::custom_field{"target_version", &::refrain::services::world_migration::world_migration_capabilities::target_version});
};

/// Generated RIDL struct 'refrain::services::world_migration::world_migration_plan'.
template <> struct custom_traits<::refrain::services::world_migration::world_migration_plan> {
    static constexpr std::string_view type_name = "refrain::services::world_migration::world_migration_plan";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"from_version", &::refrain::services::world_migration::world_migration_plan::from_version},
        refrain::reflect::custom_field{"to_version", &::refrain::services::world_migration::world_migration_plan::to_version},
        refrain::reflect::custom_field{"steps", &::refrain::services::world_migration::world_migration_plan::steps});
};

/// Generated RIDL struct 'refrain::services::world_migration::world_migration_request'.
template <> struct custom_traits<::refrain::services::world_migration::world_migration_request> {
    static constexpr std::string_view type_name = "refrain::services::world_migration::world_migration_request";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"world_path", &::refrain::services::world_migration::world_migration_request::world_path},
        refrain::reflect::custom_field{"from_version", &::refrain::services::world_migration::world_migration_request::from_version},
        refrain::reflect::custom_field{"to_version", &::refrain::services::world_migration::world_migration_request::to_version},
        refrain::reflect::custom_field{"dry_run", &::refrain::services::world_migration::world_migration_request::dry_run});
};

/// Generated RIDL struct 'refrain::services::world_migration::world_migration_report'.
template <> struct custom_traits<::refrain::services::world_migration::world_migration_report> {
    static constexpr std::string_view type_name = "refrain::services::world_migration::world_migration_report";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"from_version", &::refrain::services::world_migration::world_migration_report::from_version},
        refrain::reflect::custom_field{"to_version", &::refrain::services::world_migration::world_migration_report::to_version},
        refrain::reflect::custom_field{"steps", &::refrain::services::world_migration::world_migration_report::steps},
        refrain::reflect::custom_field{"chunks_scanned", &::refrain::services::world_migration::world_migration_report::chunks_scanned},
        refrain::reflect::custom_field{"chunks_migrated", &::refrain::services::world_migration::world_migration_report::chunks_migrated},
        refrain::reflect::custom_field{"player_records_scanned", &::refrain::services::world_migration::world_migration_report::player_records_scanned},
        refrain::reflect::custom_field{"player_records_migrated", &::refrain::services::world_migration::world_migration_report::player_records_migrated},
        refrain::reflect::custom_field{"no_op", &::refrain::services::world_migration::world_migration_report::no_op},
        refrain::reflect::custom_field{"dry_run", &::refrain::services::world_migration::world_migration_report::dry_run});
};

/// Generated RIDL struct 'refrain::services::worldgen::worldgen_config'.
template <> struct custom_traits<::refrain::services::worldgen::worldgen_config> {
    static constexpr std::string_view type_name = "refrain::services::worldgen::worldgen_config";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"seed", &::refrain::services::worldgen::worldgen_config::seed},
        refrain::reflect::custom_field{"view_distance", &::refrain::services::worldgen::worldgen_config::view_distance},
        refrain::reflect::custom_field{"flags", &::refrain::services::worldgen::worldgen_config::flags},
        refrain::reflect::custom_field{"preset", &::refrain::services::worldgen::worldgen_config::preset});
};

/// Generated RIDL struct 'refrain::services::worldgen::generate_outcome'.
template <> struct custom_traits<::refrain::services::worldgen::generate_outcome> {
    static constexpr std::string_view type_name = "refrain::services::worldgen::generate_outcome";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"stage", &::refrain::services::worldgen::generate_outcome::stage},
        refrain::reflect::custom_field{"generated_blocks", &::refrain::services::worldgen::generate_outcome::generated_blocks},
        refrain::reflect::custom_field{"elapsed_us", &::refrain::services::worldgen::generate_outcome::elapsed_us});
};

/// Generated RSC struct 'refrain::storage::block_pos'.
template <> struct custom_traits<::refrain::storage::block_pos> {
    static constexpr std::string_view type_name = "refrain::storage::block_pos";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"x", &::refrain::storage::block_pos::x},
        refrain::reflect::custom_field{"y", &::refrain::storage::block_pos::y},
        refrain::reflect::custom_field{"z", &::refrain::storage::block_pos::z});
};

/// Generated RSC struct 'refrain::storage::palette_entry'.
template <> struct custom_traits<::refrain::storage::palette_entry> {
    static constexpr std::string_view type_name = "refrain::storage::palette_entry";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"key", &::refrain::storage::palette_entry::key},
        refrain::reflect::custom_field{"count", &::refrain::storage::palette_entry::count},
        refrain::reflect::custom_field{"state", &::refrain::storage::palette_entry::state});
};

/// Generated RSC struct 'refrain::storage::section_record'.
template <> struct custom_traits<::refrain::storage::section_record> {
    static constexpr std::string_view type_name = "refrain::storage::section_record";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"y", &::refrain::storage::section_record::y},
        refrain::reflect::custom_field{"block_count", &::refrain::storage::section_record::block_count},
        refrain::reflect::custom_field{"kind", &::refrain::storage::section_record::kind},
        refrain::reflect::custom_field{"bits_per_entry", &::refrain::storage::section_record::bits_per_entry},
        refrain::reflect::custom_field{"palette", &::refrain::storage::section_record::palette},
        refrain::reflect::custom_field{"data", &::refrain::storage::section_record::data},
        refrain::reflect::custom_field{"biome_kind", &::refrain::storage::section_record::biome_kind},
        refrain::reflect::custom_field{"biome_bits_per_entry", &::refrain::storage::section_record::biome_bits_per_entry},
        refrain::reflect::custom_field{"biome_palette", &::refrain::storage::section_record::biome_palette},
        refrain::reflect::custom_field{"biome_data", &::refrain::storage::section_record::biome_data});
};

/// Generated RSC struct 'refrain::storage::light_section'.
template <> struct custom_traits<::refrain::storage::light_section> {
    static constexpr std::string_view type_name = "refrain::storage::light_section";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"y", &::refrain::storage::light_section::y},
        refrain::reflect::custom_field{"block_light", &::refrain::storage::light_section::block_light},
        refrain::reflect::custom_field{"sky_light", &::refrain::storage::light_section::sky_light});
};

/// Generated RSC struct 'refrain::storage::heightmap_record'.
template <> struct custom_traits<::refrain::storage::heightmap_record> {
    static constexpr std::string_view type_name = "refrain::storage::heightmap_record";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"name", &::refrain::storage::heightmap_record::name},
        refrain::reflect::custom_field{"bits_per_entry", &::refrain::storage::heightmap_record::bits_per_entry},
        refrain::reflect::custom_field{"data", &::refrain::storage::heightmap_record::data});
};

/// Generated RSC struct 'refrain::storage::saved_tick'.
template <> struct custom_traits<::refrain::storage::saved_tick> {
    static constexpr std::string_view type_name = "refrain::storage::saved_tick";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::storage::saved_tick::id},
        refrain::reflect::custom_field{"pos", &::refrain::storage::saved_tick::pos},
        refrain::reflect::custom_field{"priority", &::refrain::storage::saved_tick::priority},
        refrain::reflect::custom_field{"kind", &::refrain::storage::saved_tick::kind},
        refrain::reflect::custom_field{"remaining_ticks", &::refrain::storage::saved_tick::remaining_ticks});
};

/// Generated RSC struct 'refrain::storage::entity_record'.
template <> struct custom_traits<::refrain::storage::entity_record> {
    static constexpr std::string_view type_name = "refrain::storage::entity_record";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"id", &::refrain::storage::entity_record::id},
        refrain::reflect::custom_field{"x", &::refrain::storage::entity_record::x},
        refrain::reflect::custom_field{"y", &::refrain::storage::entity_record::y},
        refrain::reflect::custom_field{"z", &::refrain::storage::entity_record::z},
        refrain::reflect::custom_field{"yaw", &::refrain::storage::entity_record::yaw},
        refrain::reflect::custom_field{"pitch", &::refrain::storage::entity_record::pitch},
        refrain::reflect::custom_field{"pos", &::refrain::storage::entity_record::pos},
        refrain::reflect::custom_field{"data", &::refrain::storage::entity_record::data});
};

/// Generated RSC record 'refrain::storage::chunk'.
template <> struct custom_traits<::refrain::storage::chunk> {
    static constexpr std::string_view type_name = "refrain::storage::chunk";
    static constexpr auto fields = std::make_tuple(
        refrain::reflect::custom_field{"format_version", &::refrain::storage::chunk::format_version},
        refrain::reflect::custom_field{"status", &::refrain::storage::chunk::status},
        refrain::reflect::custom_field{"last_update", &::refrain::storage::chunk::last_update},
        refrain::reflect::custom_field{"inhabited_time", &::refrain::storage::chunk::inhabited_time},
        refrain::reflect::custom_field{"sections", &::refrain::storage::chunk::sections},
        refrain::reflect::custom_field{"heightmaps", &::refrain::storage::chunk::heightmaps},
        refrain::reflect::custom_field{"block_ticks", &::refrain::storage::chunk::block_ticks},
        refrain::reflect::custom_field{"fluid_ticks", &::refrain::storage::chunk::fluid_ticks},
        refrain::reflect::custom_field{"block_entities", &::refrain::storage::chunk::block_entities},
        refrain::reflect::custom_field{"structures", &::refrain::storage::chunk::structures},
        refrain::reflect::custom_field{"post_processing", &::refrain::storage::chunk::post_processing},
        refrain::reflect::custom_field{"blending", &::refrain::storage::chunk::blending},
        refrain::reflect::custom_field{"extra", &::refrain::storage::chunk::extra},
        refrain::reflect::custom_field{"extensions", &::refrain::storage::chunk::extensions},
        refrain::reflect::custom_field{"y_pos", &::refrain::storage::chunk::y_pos},
        refrain::reflect::custom_field{"light_sections", &::refrain::storage::chunk::light_sections},
        refrain::reflect::custom_field{"entities", &::refrain::storage::chunk::entities},
        refrain::reflect::custom_field{"light_correct", &::refrain::storage::chunk::light_correct},
        refrain::reflect::custom_field{"light_table", &::refrain::storage::chunk::light_table});
};

/// Generated RIDL extension 'refrain:net.protocol/tab_codec'.
template <> struct custom_extension_traits<::refrain::services::net_protocol::tab_codec> {
    static constexpr std::string_view id = "refrain:net.protocol/tab_codec";
    static constexpr std::string_view extends = "refrain:net.protocol";
    static constexpr std::string_view capability = "tab-codec";
    static constexpr std::uint32_t abi_major = 1;
    static constexpr std::uint32_t abi_minor = 0;
    static constexpr std::uint32_t abi_patch = 0;
};

/// Generated RIDL extension 'refrain:net.protocol/broadcast_codec'.
template <> struct custom_extension_traits<::refrain::services::net_protocol::broadcast_codec> {
    static constexpr std::string_view id = "refrain:net.protocol/broadcast_codec";
    static constexpr std::string_view extends = "refrain:net.protocol";
    static constexpr std::string_view capability = "broadcast-codec";
    static constexpr std::uint32_t abi_major = 1;
    static constexpr std::uint32_t abi_minor = 0;
    static constexpr std::uint32_t abi_patch = 0;
};

} // namespace refrain::reflect

#endif // REFRAIN_USE_REFLECTION

#endif // REFRAIN_GENERATED_CPP_REFRAIN_REFLECTION_HPP
