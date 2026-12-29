// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

// Compatibility forwarding header for the stable protocol version facade.
// Generated packet schemas depend on net wire primitives, so the version alias
// and its generated includes live under the net layer.
#include <refrain/net/protocol_current.hpp>
