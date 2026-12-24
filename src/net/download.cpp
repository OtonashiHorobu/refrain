// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/net/download.hpp>

#include <refrain/core/version.hpp>
#include <refrain/net/curl_client.hpp>

#include <fmt/format.h>

#if REFRAIN_WITH_CURL && REFRAIN_WITH_OPENSSL
#include <openssl/evp.h>
#endif

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace refrain::net {

namespace {

[[nodiscard]] auto transfer_failure(std::string message) -> error {
    return make_error(error_code::io_error, std::move(message));
}

[[nodiscard]] auto invalid_request(std::string message) -> error {
    return make_error(error_code::invalid_argument, std::move(message));
}

#if REFRAIN_WITH_CURL && REFRAIN_WITH_OPENSSL

/// Incremental SHA-1 of a response body. The download result must name the
/// exact bytes the sink accepted, and the archive can be hundreds of MiB, so
/// the digest is folded in as chunks arrive instead of after the transfer.
class sha1_stream {
  public:
    sha1_stream() noexcept : context_{EVP_MD_CTX_new()} {
        if (context_ != nullptr &&
            EVP_DigestInit_ex(context_, EVP_sha1(), nullptr) != 1) {
            EVP_MD_CTX_free(context_);
            context_ = nullptr;
        }
    }

    sha1_stream(const sha1_stream &) = delete;
    auto operator=(const sha1_stream &) -> sha1_stream & = delete;
    sha1_stream(sha1_stream &&) = delete;
    auto operator=(sha1_stream &&) -> sha1_stream & = delete;

    ~sha1_stream() {
        if (context_ != nullptr) {
            EVP_MD_CTX_free(context_);
        }
    }

    [[nodiscard]] auto ready() const noexcept -> bool {
        return context_ != nullptr;
    }

    [[nodiscard]] auto update(std::span<const std::byte> chunk) -> bool {
        return chunk.empty() ||
               EVP_DigestUpdate(context_, chunk.data(), chunk.size()) == 1;
    }

    [[nodiscard]] auto finish(sha1_digest &digest) noexcept -> bool {
        unsigned int length{0};
        return EVP_DigestFinal_ex(
                   context_, reinterpret_cast<unsigned char *>(digest.data()),
                   &length) == 1 &&
               length == digest.size();
    }

  private:
    EVP_MD_CTX *context_{nullptr};
};

/// One in-flight transfer: the sink, the running digest and the failure the
/// libcurl callback reported (libcurl only sees a short write, not the error).
struct transfer_state {
    download_sink *sink{nullptr};
    std::uint64_t max_bytes{0};
    std::uint64_t received{0};
    sha1_stream hasher{};
    bool failed{false};
    error failure{};
};

void report_failure(transfer_state &state, error cause) {
    if (!state.failed) {
        state.failed = true;
        state.failure = std::move(cause);
    }
}

[[nodiscard]] auto write_body(char *data, std::size_t size, std::size_t count,
                              void *userdata) -> std::size_t {
    auto &state{*static_cast<transfer_state *>(userdata)};
    if (size != 0 && count > std::numeric_limits<std::size_t>::max() / size) {
        report_failure(state,
                       transfer_failure("the response chunk length overflows"));
        return 0;
    }
    const auto length{size * count};
    if (length == 0) {
        return 0;
    }
    if (static_cast<std::uint64_t>(length) > state.max_bytes - state.received) {
        report_failure(state,
                       transfer_failure(fmt::format(
                           "the response exceeds the {} byte download limit",
                           state.max_bytes)));
        return 0;
    }
    const auto chunk{std::as_bytes(std::span{data, length})};
    if (!state.hasher.update(chunk)) {
        report_failure(state,
                       transfer_failure("failed to hash the response body"));
        return 0;
    }
    if (!state.sink->write(chunk)) {
        report_failure(state, transfer_failure("the download sink failed"));
        return 0;
    }
    state.received += length;
    return length;
}

/// Buffers a small metadata response in memory.
class text_sink final : public download_sink {
  public:
    explicit text_sink(std::size_t max_bytes) : max_bytes_{max_bytes} {}

    [[nodiscard]] auto write(std::span<const std::byte> chunk)
        -> status override {
        if (chunk.size() > max_bytes_ - body_.size()) {
            return std::unexpected{transfer_failure(
                fmt::format("the response exceeds the {} byte document limit",
                            max_bytes_))};
        }
        body_.append(reinterpret_cast<const char *>(chunk.data()),
                     chunk.size());
        return {};
    }

    [[nodiscard]] auto body() && -> std::string { return std::move(body_); }

  private:
    std::size_t max_bytes_{0};
    std::string body_{};
};

[[nodiscard]] auto curl_ready() noexcept -> bool {
    return detail::curl_ready();
}

[[nodiscard]] auto curl_error(int code, std::string_view url) -> error {
    const auto message{fmt::format("download of {} failed: {}", url,
                                   detail::curl_error_text(code))};
    if (detail::curl_is_timeout(code)) {
        return make_error(error_code::timeout, message);
    }
    if (detail::curl_is_tls_error(code)) {
        return make_error(error_code::permission_denied, message);
    }
    return make_error(error_code::io_error, message);
}

[[nodiscard]] auto validate_url(std::string_view url) -> status {
    return detail::validate_https_url(url);
}

[[nodiscard]] auto validate_timeout(std::chrono::milliseconds timeout)
    -> status {
    return detail::validate_curl_timeout(timeout, 3'600'000L);
}

[[nodiscard]] auto make_request_headers() -> result<detail::curl_header_list> {
    detail::curl_header_list headers;
    const std::array<std::string, 2> lines{
        "Accept: application/json",
        fmt::format("User-Agent: Refrain/{}",
                    refrain::version::release_version)};
    for (const auto &line : lines) {
        if (auto appended = headers.append(line); !appended) {
            return std::unexpected{transfer_failure(appended.error().message)};
        }
    }
    return headers;
}

class curl_download_transport final : public download_transport {
  public:
    [[nodiscard]] auto fetch_text(std::string_view url, std::size_t max_bytes,
                                  std::chrono::milliseconds timeout)
        -> result<std::string> override {
        if (!curl_ready()) {
            return std::unexpected{
                transfer_failure("libcurl could not initialize")};
        }
        if (auto valid{validate_url(url)}; !valid) {
            return std::unexpected{valid.error()};
        }
        if (auto valid{validate_timeout(timeout)}; !valid) {
            return std::unexpected{valid.error()};
        }
        if (max_bytes == 0) {
            return std::unexpected{
                invalid_request("download document limit must be positive")};
        }
        const std::string url_text{url};
        auto handle{detail::make_curl_handle()};
        if (!handle) {
            return std::unexpected{transfer_failure(handle.error().message)};
        }
        text_sink sink{max_bytes};
        transfer_state state{
            .sink = &sink, .max_bytes = static_cast<std::uint64_t>(max_bytes)};
        if (!state.hasher.ready()) {
            return std::unexpected{
                transfer_failure("could not allocate the SHA-1 state")};
        }
        auto headers{make_request_headers()};
        if (!headers) {
            return std::unexpected{std::move(headers.error())};
        }
        const detail::curl_request_setup setup{.url = url_text,
                                               .timeout = timeout,
                                               .max_redirects = 5,
                                               .write = &write_body,
                                               .write_userdata = &state,
                                               .headers = &*headers};
        if (auto configured{detail::configure_curl_handle(*handle, setup)};
            !configured) {
            return std::unexpected{
                transfer_failure(configured.error().message)};
        }
        const int performed{detail::curl_perform(*handle)};
        if (state.failed) {
            return std::unexpected{std::move(state.failure)};
        }
        if (performed != 0) {
            return std::unexpected{curl_error(performed, url_text)};
        }
        auto status{detail::curl_response_status(*handle)};
        if (!status) {
            return std::unexpected{transfer_failure(fmt::format(
                "download of {} returned no HTTP status", url_text))};
        }
        if (*status < 200 || *status > 299) {
            return std::unexpected{transfer_failure(fmt::format(
                "download of {} returned HTTP {}", url_text, *status))};
        }
        return std::move(sink).body();
    }

    [[nodiscard]] auto download(const download_request &request,
                                download_sink &sink)
        -> result<download_result> override {
        if (!curl_ready()) {
            return std::unexpected{
                transfer_failure("libcurl could not initialize")};
        }
        if (auto valid{validate_url(request.url)}; !valid) {
            return std::unexpected{valid.error()};
        }
        if (auto valid{validate_timeout(request.timeout)}; !valid) {
            return std::unexpected{valid.error()};
        }
        if (request.max_bytes == 0) {
            return std::unexpected{
                invalid_request("download body limit must be positive")};
        }
        auto handle{detail::make_curl_handle()};
        if (!handle) {
            return std::unexpected{transfer_failure(handle.error().message)};
        }
        transfer_state state{.sink = &sink, .max_bytes = request.max_bytes};
        if (!state.hasher.ready()) {
            return std::unexpected{
                transfer_failure("could not allocate the SHA-1 state")};
        }
        auto headers{make_request_headers()};
        if (!headers) {
            return std::unexpected{std::move(headers.error())};
        }
        const detail::curl_request_setup setup{.url = request.url,
                                               .timeout = request.timeout,
                                               .max_redirects = 5,
                                               .write = &write_body,
                                               .write_userdata = &state,
                                               .headers = &*headers};
        if (auto configured{detail::configure_curl_handle(*handle, setup)};
            !configured) {
            return std::unexpected{
                transfer_failure(configured.error().message)};
        }
        const int performed{detail::curl_perform(*handle)};
        if (state.failed) {
            return std::unexpected{std::move(state.failure)};
        }
        if (performed != 0) {
            return std::unexpected{curl_error(performed, request.url)};
        }
        auto status{detail::curl_response_status(*handle)};
        if (!status) {
            return std::unexpected{transfer_failure(fmt::format(
                "download of {} returned no HTTP status", request.url))};
        }
        if (*status < 200 || *status > 299) {
            return std::unexpected{transfer_failure(fmt::format(
                "download of {} returned HTTP {}", request.url, *status))};
        }
        download_result result{.bytes = state.received};
        if (!state.hasher.finish(result.sha1)) {
            return std::unexpected{
                transfer_failure("failed to finalize the response digest")};
        }
        return result;
    }
};

#endif // REFRAIN_WITH_CURL && REFRAIN_WITH_OPENSSL

} // namespace

auto make_curl_download_transport()
    -> result<std::unique_ptr<download_transport>> {
#if REFRAIN_WITH_CURL && REFRAIN_WITH_OPENSSL
    try {
        return std::unique_ptr<download_transport>{
            std::make_unique<curl_download_transport>()};
    } catch (const std::bad_alloc &) {
        return std::unexpected{
            make_error(error_code::unsupported,
                       "could not allocate the libcurl download transport")};
    }
#else
    return std::unexpected{make_error(
        error_code::unsupported, "downloads need a libcurl and OpenSSL build")};
#endif
}

} // namespace refrain::net
