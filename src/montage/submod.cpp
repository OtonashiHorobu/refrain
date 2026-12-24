// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <montage/submod.hpp>

#include <montage/scope.hpp>
#include <refrain/core/semver.hpp>

#include <algorithm>
#include <set>
#include <string>
#include <utility>

#include <fmt/format.h>

namespace montage {

auto service_requirement::key() const -> std::string {
    const auto effective{instance.empty() ? std::string_view{"default"}
                                          : std::string_view{instance}};
    return fmt::format("{}#{}", service, effective);
}

namespace {

[[nodiscard]] auto is_valid_service_key(std::string_view key) noexcept -> bool {
    const auto separator{key.find(':')};
    if (separator == std::string_view::npos || separator == 0 ||
        separator + 1 >= key.size() ||
        key.find(':', separator + 1) != std::string_view::npos) {
        return false;
    }
    for (const auto part :
         {key.substr(0, separator), key.substr(separator + 1)}) {
        std::size_t start{0};
        while (start < part.size()) {
            const auto dot{part.find('.', start)};
            const auto segment{part.substr(
                start, dot == std::string_view::npos ? dot : dot - start)};
            if (segment.empty() || segment == "." || segment == "..") {
                return false;
            }
            for (const char character : segment) {
                const bool valid{(character >= 'a' && character <= 'z') ||
                                 (character >= '0' && character <= '9') ||
                                 character == '_' || character == '-'};
                if (!valid) {
                    return false;
                }
            }
            if (dot == std::string_view::npos) {
                break;
            }
            start = dot + 1;
        }
    }
    return true;
}

} // namespace

auto default_submod_descriptor(std::string_view mod_id,
                               submod_descriptor::apply_fn apply)
    -> submod_descriptor {
    return submod_descriptor{
        .id = std::string{mod_id},
        .mod_id = std::string{mod_id},
        .apply = std::move(apply),
    };
}

auto validate_submod_descriptor(const submod_descriptor &descriptor)
    -> refrain::status {
    if (descriptor.id.empty() || descriptor.mod_id.empty()) {
        return std::unexpected{
            refrain::make_error(refrain::error_code::invalid_argument,
                                "submod: descriptor needs an id and a mod id")};
    }
    // A submod id is `<mod_id>[:<local-name>]`; the mod id names the package
    // that declared it, never a submod version or signature.
    if (!descriptor.id.starts_with(descriptor.mod_id)) {
        return std::unexpected{refrain::make_error(
            refrain::error_code::invalid_argument,
            fmt::format("submod: id '{}' is not declared by mod '{}'",
                        descriptor.id, descriptor.mod_id))};
    }
    if (descriptor.id.size() > descriptor.mod_id.size() &&
        descriptor.id[descriptor.mod_id.size()] != ':') {
        return std::unexpected{refrain::make_error(
            refrain::error_code::invalid_argument,
            fmt::format("submod: id '{}' has an invalid local name separator",
                        descriptor.id))};
    }
    std::set<std::string> required_keys{};
    for (const auto &requirement : descriptor.required) {
        if (!is_valid_service_key(requirement.service)) {
            return std::unexpected{refrain::make_error(
                refrain::error_code::invalid_argument,
                fmt::format("submod '{}': invalid service key '{}'",
                            descriptor.id, requirement.service))};
        }
        if (!requirement.version_range.empty() &&
            !refrain::core::parse_range(requirement.version_range)) {
            return std::unexpected{refrain::make_error(
                refrain::error_code::parse_error,
                fmt::format("submod '{}': invalid SemVer range '{}' for '{}'",
                            descriptor.id, requirement.version_range,
                            requirement.service))};
        }
        if (!required_keys.insert(requirement.key()).second) {
            return std::unexpected{refrain::make_error(
                refrain::error_code::already_exists,
                fmt::format("submod '{}': duplicate required service '{}'",
                            descriptor.id, requirement.key()))};
        }
    }
    std::set<std::string> provided{};
    for (const auto &service : descriptor.provides) {
        if (!is_valid_service_key(service)) {
            return std::unexpected{refrain::make_error(
                refrain::error_code::invalid_argument,
                fmt::format("submod '{}': invalid provided service key '{}'",
                            descriptor.id, service))};
        }
        if (!provided.insert(service).second) {
            return std::unexpected{refrain::make_error(
                refrain::error_code::already_exists,
                fmt::format("submod '{}': duplicate provided service '{}'",
                            descriptor.id, service))};
        }
    }
    return refrain::status_ok();
}

auto parse_service_requirement(std::string_view text)
    -> refrain::result<service_requirement> {
    service_requirement requirement{};
    auto remainder{text};
    if (const auto bar{remainder.rfind('|')}; bar != std::string_view::npos) {
        auto mode{parse_composition_mode(remainder.substr(bar + 1))};
        if (!mode) {
            return std::unexpected{std::move(mode.error())};
        }
        requirement.mode = *mode;
        remainder = remainder.substr(0, bar);
    }
    if (const auto hash{remainder.find('#')}; hash != std::string_view::npos) {
        requirement.instance = std::string{remainder.substr(hash + 1)};
        remainder = remainder.substr(0, hash);
    }
    if (const auto at{remainder.find('@')}; at != std::string_view::npos) {
        requirement.version_range = std::string{remainder.substr(at + 1)};
        remainder = remainder.substr(0, at);
    }
    requirement.service = std::string{remainder};
    if (auto checked{validate_submod_descriptor(submod_descriptor{
            .id = "parse", .mod_id = "parse", .required = {requirement}})};
        !checked) {
        return std::unexpected{std::move(checked.error())};
    }
    return requirement;
}

} // namespace montage
