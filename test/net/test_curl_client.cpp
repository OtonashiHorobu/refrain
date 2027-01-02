// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/net/auth.hpp>
#include <refrain/net/curl_client.hpp>
#include <refrain/net/download.hpp>

#include <boost/ut.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>

namespace {

using boost::ut::expect;
using boost::ut::suite;
using namespace boost::ut::literals;

namespace net = refrain::net;

struct discard_sink final : net::download_sink {
    [[nodiscard]] auto write(std::span<const std::byte>)
        -> refrain::status override {
        return {};
    }
};

[[nodiscard]] auto valid_auth_request() -> net::http_request {
    return net::http_request{
        .method = "GET",
        .url = "https://example.test/session/minecraft/hasJoined",
        .headers = {"Accept: application/json"},
        .body = {},
        .timeout = std::chrono::milliseconds{1000}};
}

[[nodiscard]] auto valid_download_request() -> net::download_request {
    return net::download_request{.url = "https://example.test/version.json",
                                 .max_bytes = 1024,
                                 .timeout = std::chrono::milliseconds{1000}};
}

suite curl_client_tests = [] {
    "curl/client policy fixes TLS verification and disables proxies"_test = [] {
        const auto policy{net::detail::curl_policy()};
        expect(policy.verify_peer);
        expect(policy.verify_host == 2L);
        expect(policy.protocols == "https");
        expect(policy.redir_protocols == "https");
        expect(policy.proxy.empty());
        expect(policy.proxy.data() != nullptr);
        expect(policy.nosignal == 1L);
    };

    "curl/client shared validation rejects insecure URLs and deadlines"_test =
        [] {
            const std::array<std::string_view, 10> insecure_urls{
                "",
                "http://example.test",
                "ftp://example.test",
                "https://",
                "https:///path",
                "https://?x=1",
                "https://#frag",
                "https://example.test/a\r\nHeader: value",
                "https://exa mple.test",
                std::string_view{"https://example.test/a\0b",
                                 sizeof("https://example.test/a\0b") - 1}};
            for (const auto url : insecure_urls) {
                const auto valid{net::detail::validate_https_url(url)};
                expect(!valid) << "expected rejection of '" << url << "'";
                if (valid) {
                    continue;
                }
                expect(valid.error().code ==
                       refrain::error_code::invalid_argument);
                expect(valid.error().message.find("example.test") ==
                       std::string::npos);
                expect(valid.error().message.find('\r') == std::string::npos);
                expect(valid.error().message.find('\n') == std::string::npos);
                expect(valid.error().message.find('\0') == std::string::npos);
            }
            expect(static_cast<bool>(
                net::detail::validate_https_url("https://example.test/a?b=1")));

            for (const auto timeout :
                 {std::chrono::milliseconds{0}, std::chrono::milliseconds{-1},
                  std::chrono::milliseconds{3'600'001},
                  std::chrono::milliseconds{1LL << 31},
                  std::chrono::milliseconds{1LL << 32}}) {
                expect(
                    !net::detail::validate_curl_timeout(timeout, 3'600'000L));
            }
            expect(static_cast<bool>(net::detail::validate_curl_timeout(
                std::chrono::milliseconds{1}, 3'600'000L)));
            expect(static_cast<bool>(net::detail::validate_curl_timeout(
                std::chrono::minutes{10}, 3'600'000L)));
        };

    "curl/client shared setup rejects insecure requests"_test = [] {
        auto handle{net::detail::make_curl_handle()};
        if (!handle) {
            expect(handle.error().code == refrain::error_code::unsupported);
            return;
        }
        const auto sink = [](char *, std::size_t, std::size_t,
                             void *) -> std::size_t { return 0; };
        net::detail::curl_request_setup setup{
            .url = "https://example.test/file",
            .timeout = std::chrono::milliseconds{1000},
            .max_redirects = 5,
            .write = sink,
        };
        expect(static_cast<bool>(
            net::detail::configure_curl_handle(*handle, setup)));

        for (const std::string_view insecure :
             {"http://example.test", "https://", "https:///path",
              "https://?x=1", "https://example.test/a\r\nX: y"}) {
            setup.url = insecure;
            const auto configured{
                net::detail::configure_curl_handle(*handle, setup)};
            expect(!configured);
            expect(configured.error().code ==
                   refrain::error_code::invalid_argument);
        }
        setup.url = "https://example.test/file";
        for (const auto timeout : {std::chrono::milliseconds{0},
                                   std::chrono::milliseconds{1LL << 31},
                                   std::chrono::milliseconds{1LL << 32}}) {
            setup.timeout = timeout;
            expect(!net::detail::configure_curl_handle(*handle, setup));
        }
        setup.timeout = std::chrono::milliseconds{1000};
        setup.write = nullptr;
        expect(!net::detail::configure_curl_handle(*handle, setup));
        setup.write = sink;
        setup.method = "PUT";
        expect(!net::detail::configure_curl_handle(*handle, setup));
    };

    "curl/auth and curl/download reject the same insecure configurations"_test =
        [] {
            auto auth{net::make_curl_transport()};
            auto download{net::make_curl_download_transport()};
            if (!auth || !download) {
                expect(!auth);
                expect(!download);
                expect(net::auth_error_of(auth.error()) ==
                       net::auth_error::unsupported);
                expect(download.error().code ==
                       refrain::error_code::unsupported);
                return;
            }
            discard_sink sink;
            const std::array<std::string_view, 6> insecure_urls{
                "http://example.test/session/minecraft/hasJoined",
                "ftp://example.test/version.json",
                "https://",
                "https:///path",
                "https://?x=1",
                "https://example.test/a\r\nHeader: value"};
            for (const auto url : insecure_urls) {
                auto auth_request{valid_auth_request()};
                auth_request.url = std::string{url};
                const auto auth_result{(*auth)->send(auth_request)};
                expect(!auth_result) << "auth accepted '" << url << "'";
                expect(net::auth_error_of(auth_result.error()) ==
                       net::auth_error::invalid_argument);
                expect(auth_result.error().message.find("example.test") ==
                       std::string::npos);
                expect(auth_result.error().message.find('\r') ==
                       std::string::npos);

                expect(!(*download)->fetch_text(
                    url, 1024, std::chrono::milliseconds{1000}));
                auto download_request{valid_download_request()};
                download_request.url = std::string{url};
                expect(!(*download)->download(download_request, sink));
            }

            // Every timeout in this loop is rejected before either transport
            // reaches libcurl, so the test performs no network I/O.
            for (const auto timeout :
                 {std::chrono::milliseconds{0}, std::chrono::milliseconds{-5},
                  std::chrono::milliseconds{3'600'001},
                  std::chrono::milliseconds{1LL << 31},
                  std::chrono::milliseconds{1LL << 32}}) {
                auto auth_request{valid_auth_request()};
                auth_request.timeout = timeout;
                const auto auth_result{(*auth)->send(auth_request)};
                expect(!auth_result);
                expect(net::auth_error_of(auth_result.error()) ==
                       net::auth_error::invalid_argument);

                expect(!(*download)->fetch_text(valid_download_request().url,
                                                1024, timeout));
                auto download_request{valid_download_request()};
                download_request.timeout = timeout;
                expect(!(*download)->download(download_request, sink));
            }

            // Auth has a tighter deadline ceiling than download; 60001 ms is
            // rejected by auth while still within the download validator's
            // range, so check it on auth alone without calling download.
            auto auth_ceiling{valid_auth_request()};
            auth_ceiling.timeout = std::chrono::milliseconds{60'001};
            const auto ceiling_result{(*auth)->send(auth_ceiling)};
            expect(!ceiling_result);
            expect(net::auth_error_of(ceiling_result.error()) ==
                   net::auth_error::invalid_argument);
            expect(static_cast<bool>(net::detail::validate_curl_timeout(
                std::chrono::milliseconds{60'001}, 3'600'000L)));

            auto bad_header{valid_auth_request()};
            bad_header.headers = {"Accept: application/json\r\nX: injected"};
            const auto auth_result{(*auth)->send(bad_header)};
            expect(!auth_result);
            expect(net::auth_error_of(auth_result.error()) ==
                   net::auth_error::invalid_argument);
        };
};

} // namespace
