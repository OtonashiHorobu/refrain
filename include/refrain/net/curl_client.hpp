// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/core/error.hpp>

#include <chrono>
#include <cstddef>
#include <string_view>

namespace refrain::net::detail {

// Shared libcurl security configuration for the authentication and download
// transports. Certificate and host-name verification are always on, only HTTPS
// is permitted on the initial request and every redirect, and proxies are
// disabled so an ambient proxy environment variable cannot redirect a verified
// request through an intermediary.
struct curl_security_policy {
    bool verify_peer{true};
    long verify_host{2L};
    std::string_view protocols{"https"};
    std::string_view redir_protocols{"https"};
    std::string_view proxy{""};
    long nosignal{1L};
};

[[nodiscard]] auto curl_policy() noexcept -> curl_security_policy;

/// Signature accepted by libcurl's CURLOPT_WRITEFUNCTION.
using curl_write_callback = std::size_t (*)(char *, std::size_t, std::size_t,
                                            void *);

/// Owns one libcurl easy handle. Cleanup happens in the destructor because the
/// build disables exceptions and every failure path returns an error value.
class curl_handle {
  public:
    curl_handle() noexcept = default;
    explicit curl_handle(void *native) noexcept;
    ~curl_handle();
    curl_handle(const curl_handle &) = delete;
    auto operator=(const curl_handle &) -> curl_handle & = delete;
    curl_handle(curl_handle &&other) noexcept;
    auto operator=(curl_handle &&other) noexcept -> curl_handle &;

    [[nodiscard]] auto valid() const noexcept -> bool;
    [[nodiscard]] auto native() const noexcept -> void *;

  private:
    void *native_{nullptr};
};

/// Owns the request header list. libcurl borrows its string pointers during
/// the transfer, so the list must outlive `curl_perform`.
class curl_header_list {
  public:
    curl_header_list() noexcept = default;
    ~curl_header_list();
    curl_header_list(const curl_header_list &) = delete;
    auto operator=(const curl_header_list &) -> curl_header_list & = delete;
    curl_header_list(curl_header_list &&other) noexcept;
    auto operator=(curl_header_list &&other) noexcept -> curl_header_list &;

    [[nodiscard]] auto append(std::string_view line) -> status;
    [[nodiscard]] auto empty() const noexcept -> bool;
    [[nodiscard]] auto native() const noexcept -> void *;

  private:
    void *native_{nullptr};
};

/// All caller-owned string views stay alive until after `curl_perform`.
struct curl_request_setup {
    std::string_view url{};
    std::chrono::milliseconds timeout{};
    long max_redirects{0};
    std::string_view method{"GET"};
    std::string_view body{};
    curl_write_callback write{nullptr};
    void *write_userdata{nullptr};
    const curl_header_list *headers{nullptr};
};

/// Initializes libcurl once for the process; returns false if initialization
/// failed, in which case no client may perform a request.
[[nodiscard]] auto curl_ready() noexcept -> bool;

[[nodiscard]] auto make_curl_handle() -> result<curl_handle>;

/// Rejects non-HTTPS URLs, URLs without a host and URLs containing whitespace,
/// NUL or control characters before libcurl can interpret them.
[[nodiscard]] auto validate_https_url(std::string_view url) -> status;

/// Rejects deadlines outside 1..`max_ms` milliseconds.
[[nodiscard]] auto validate_curl_timeout(std::chrono::milliseconds timeout,
                                         long max_ms) -> status;

/// Applies the shared security, timeout, proxy, header and method options to
/// one handle. Failure leaves the handle unusable for the request.
[[nodiscard]] auto configure_curl_handle(curl_handle &handle,
                                         const curl_request_setup &setup)
    -> status;

/// Performs the configured request and returns the libcurl status code cast to
/// `int` (zero means success).
[[nodiscard]] auto curl_perform(curl_handle &handle) -> int;

/// Reads back the HTTP status reported by the last performed request.
[[nodiscard]] auto curl_response_status(curl_handle &handle) -> result<long>;

[[nodiscard]] auto curl_is_tls_error(int code) noexcept -> bool;
[[nodiscard]] auto curl_is_timeout(int code) noexcept -> bool;
[[nodiscard]] auto curl_error_text(int code) noexcept -> std::string_view;

} // namespace refrain::net::detail
