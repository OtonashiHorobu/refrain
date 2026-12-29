// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

// Ownership of server.properties moved to the app layer. These aliases keep
// existing server-side call sites source-compatible without reversing the
// app/server include direction.

#include <refrain/app/server_properties.hpp>

namespace refrain::server {

using refrain::app::apply_server_properties;
using refrain::app::import_server_properties;
using refrain::app::parse_server_properties;
using refrain::app::server_properties;
using refrain::app::server_properties_import_mode;
using refrain::app::server_properties_import_report;

} // namespace refrain::server
