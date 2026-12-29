// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

// Stable facade for the protocol version this build serves. Generated packet
// schemas depend on net wire primitives, so the version alias lives in the net
// layer; the protocol facade forwards to this header for external callers.
// Adding a protocol version updates only this alias and the version-specific
// provider.

#include <refrain/core/version.hpp>
#include <refrain/schema/protocol/777/configuration_clientbound.hpp>
#include <refrain/schema/protocol/777/configuration_serverbound.hpp>
#include <refrain/schema/protocol/777/handshake_serverbound.hpp>
#include <refrain/schema/protocol/777/login_clientbound.hpp>
#include <refrain/schema/protocol/777/login_serverbound.hpp>
#include <refrain/schema/protocol/777/play_clientbound.hpp>
#include <refrain/schema/protocol/777/play_serverbound.hpp>
#include <refrain/schema/protocol/777/status_clientbound.hpp>
#include <refrain/schema/protocol/777/status_serverbound.hpp>

#include <cstdint>
#include <string_view>

namespace refrain::protocol {

namespace current = v777;

/// The protocol number of this facade's version. Client tooling and identity
/// declarations read this constant, so a literal protocol number appears only
/// here and inside the matching versioned provider — never in acceptance or
/// status control flow.
inline constexpr std::uint32_t protocol_number{777U};

/// The declared acceptance window for this facade's protocol, in version-window
/// grammar: one inclusive range `lo-hi`, or a comma-separated version list. The
/// server shell speaks this facade's wire format only, so a provider whose
/// window extends past it must also offer translation before those versions can
/// be admitted.
inline constexpr std::string_view protocol_window{"777"};

/// The game release this facade's wire format belongs to. The release name has
/// one shared declaration so version reporting, game-data acquisition and the
/// protocol facade cannot name different releases.
inline constexpr std::string_view game_release{
    refrain::version::game_data_version};

} // namespace refrain::protocol
