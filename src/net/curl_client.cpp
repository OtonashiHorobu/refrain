// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/net/curl_client.hpp>

#include <fmt/format.h>

#if REFRAIN_WITH_CURL
#include <curl/curl.h>
#endif

#include <chrono>
#include <cstddef>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>

namespace refrain::net::detail {

namespace {

[[nodiscard]] auto invalid(std::string_view detail) -> error {
    return make_error(error_code::invalid_argument, detail);
}

[[nodiscard]] auto is_control_or_space(char character) noexcept -> bool {
    const auto value{static_cast<unsigned char>(character)};
    return value <= 0x20U || value == 0x7FU;
}

#if REFRAIN_WITH_CURL
struct slist_deleter {
    void operator()(curl_slist *list) const noexcept {
        if (list != nullptr) {
            curl_slist_free_all(list);
        }
    }
};

using owned_slist = std::unique_ptr<curl_slist, slist_deleter>;

#endif // REFRAIN_WITH_CURL

} // namespace

auto curl_policy() noexcept -> curl_security_policy {
    return curl_security_policy{};
}

curl_handle::curl_handle(void *native) noexcept : native_{native} {}

curl_handle::~curl_handle() {
#if REFRAIN_WITH_CURL
    if (native_ != nullptr) {
        curl_easy_cleanup(static_cast<CURL *>(native_));
    }
#endif
}

curl_handle::curl_handle(curl_handle &&other) noexcept
    : native_{std::exchange(other.native_, nullptr)} {}

auto curl_handle::operator=(curl_handle &&other) noexcept -> curl_handle & {
    if (this != &other) {
#if REFRAIN_WITH_CURL
        if (native_ != nullptr) {
            curl_easy_cleanup(static_cast<CURL *>(native_));
        }
#endif
        native_ = std::exchange(other.native_, nullptr);
    }
    return *this;
}

auto curl_handle::valid() const noexcept -> bool { return native_ != nullptr; }

auto curl_handle::native() const noexcept -> void * { return native_; }

curl_header_list::~curl_header_list() {
#if REFRAIN_WITH_CURL
    if (native_ != nullptr) {
        curl_slist_free_all(static_cast<curl_slist *>(native_));
    }
#endif
}

curl_header_list::curl_header_list(curl_header_list &&other) noexcept
    : native_{std::exchange(other.native_, nullptr)} {}

auto curl_header_list::operator=(curl_header_list &&other) noexcept
    -> curl_header_list & {
    if (this != &other) {
#if REFRAIN_WITH_CURL
        if (native_ != nullptr) {
            curl_slist_free_all(static_cast<curl_slist *>(native_));
        }
#endif
        native_ = std::exchange(other.native_, nullptr);
    }
    return *this;
}

auto curl_header_list::append(std::string_view line) -> status {
#if REFRAIN_WITH_CURL
    if (line.empty() || line.find('\0') != std::string_view::npos ||
        line.find_first_of("\r\n") != std::string_view::npos) {
        return std::unexpected{invalid("libcurl request header is malformed")};
    }
    owned_slist list{static_cast<curl_slist *>(native_)};
    const std::string text{line};
    curl_slist *updated{curl_slist_append(list.get(), text.c_str())};
    if (updated == nullptr) {
        native_ = nullptr;
        return std::unexpected{make_error(
            error_code::out_of_memory, "could not allocate request headers")};
    }
    native_ = updated;
    (void)list.release();
    return status_ok();
#else
    (void)line;
    return std::unexpected{make_error(error_code::unsupported,
                                      "libcurl support is not compiled in")};
#endif
}

auto curl_header_list::empty() const noexcept -> bool {
    return native_ == nullptr;
}

auto curl_header_list::native() const noexcept -> void * { return native_; }

auto curl_ready() noexcept -> bool {
#if REFRAIN_WITH_CURL
    static std::once_flag flag;
    static bool ready{false};
    std::call_once(flag, [] {
        ready = curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
    });
    return ready;
#else
    return false;
#endif
}

auto make_curl_handle() -> result<curl_handle> {
#if REFRAIN_WITH_CURL
    if (!curl_ready()) {
        return std::unexpected{make_error(error_code::unsupported,
                                          "libcurl could not initialize")};
    }
    CURL *handle{curl_easy_init()};
    if (handle == nullptr) {
        return std::unexpected{make_error(
            error_code::out_of_memory, "could not allocate a libcurl handle")};
    }
    return curl_handle{handle};
#else
    return std::unexpected{make_error(error_code::unsupported,
                                      "libcurl support is not compiled in")};
#endif
}

auto validate_https_url(std::string_view url) -> status {
    constexpr std::string_view scheme{"https://"};
    if (!url.starts_with(scheme) || url.size() == scheme.size()) {
        return std::unexpected{invalid("url must use https")};
    }
    // Error messages stay generic: request URLs can identify a player and may
    // contain control bytes supplied by an untrusted caller.
    const auto authority_end{url.find_first_of("/?#", scheme.size())};
    const auto authority_size{
        (authority_end == std::string_view::npos ? url.size() : authority_end) -
        scheme.size()};
    if (authority_size == 0) {
        return std::unexpected{invalid("url has no host")};
    }
    for (const char character : url) {
        if (is_control_or_space(character)) {
            return std::unexpected{
                invalid("url contains an invalid character")};
        }
    }
    return status_ok();
}

auto validate_curl_timeout(std::chrono::milliseconds timeout, long max_ms)
    -> status {
    // Compare in the wider duration representation so a 32-bit `long` on
    // Windows cannot wrap a large timeout into a valid small value.
    if (timeout.count() < 1 ||
        timeout.count() > static_cast<std::chrono::milliseconds::rep>(max_ms)) {
        return std::unexpected{
            invalid(fmt::format("request timeout must be 1..{} ms", max_ms))};
    }
    return status_ok();
}

auto configure_curl_handle(curl_handle &handle, const curl_request_setup &setup)
    -> status {
#if REFRAIN_WITH_CURL
    if (!handle.valid()) {
        return std::unexpected{make_error(error_code::not_initialized,
                                          "libcurl handle is not initialized")};
    }
    auto valid_url{validate_https_url(setup.url)};
    if (!valid_url) {
        return std::unexpected{std::move(valid_url.error())};
    }
    auto valid_timeout{validate_curl_timeout(setup.timeout, 3'600'000L)};
    if (!valid_timeout) {
        return std::unexpected{std::move(valid_timeout.error())};
    }
    if (setup.write == nullptr) {
        return std::unexpected{invalid("libcurl response callback is missing")};
    }
    if (setup.method != "GET" && setup.method != "POST") {
        return std::unexpected{
            invalid("libcurl transport only supports GET and POST")};
    }
    if (setup.max_redirects < 0) {
        return std::unexpected{
            invalid("libcurl redirect limit must not be negative")};
    }

    CURL *curl{static_cast<CURL *>(handle.native())};
    const auto set = [curl](CURLoption option, auto value) {
        return curl_easy_setopt(curl, option, value) == CURLE_OK;
    };
    const auto &policy{curl_policy()};
    const std::string url_text{setup.url};
    // Validation above bounds the value before narrowing to `long`.
    const auto timeout_ms{static_cast<long>(setup.timeout.count())};
    const bool configured{
        set(CURLOPT_URL, url_text.c_str()) &&
        set(CURLOPT_NOSIGNAL, policy.nosignal) &&
        set(CURLOPT_FOLLOWLOCATION, setup.max_redirects > 0 ? 1L : 0L) &&
        set(CURLOPT_MAXREDIRS, setup.max_redirects) &&
        set(CURLOPT_SSL_VERIFYPEER, policy.verify_peer ? 1L : 0L) &&
        set(CURLOPT_SSL_VERIFYHOST, policy.verify_host) &&
        set(CURLOPT_PROTOCOLS_STR, policy.protocols.data()) &&
        set(CURLOPT_REDIR_PROTOCOLS_STR, policy.redir_protocols.data()) &&
        set(CURLOPT_PROXY, policy.proxy.data()) &&
        set(CURLOPT_TIMEOUT_MS, timeout_ms) &&
        set(CURLOPT_CONNECTTIMEOUT_MS, timeout_ms) &&
        set(CURLOPT_WRITEFUNCTION, setup.write) &&
        set(CURLOPT_WRITEDATA, setup.write_userdata) &&
        (setup.headers == nullptr || setup.headers->empty() ||
         set(CURLOPT_HTTPHEADER, setup.headers->native()))};
    if (!configured) {
        return std::unexpected{make_error(
            error_code::io_error, "could not configure the libcurl request")};
    }
    if (setup.method == "POST") {
        if (!set(CURLOPT_POST, 1L) ||
            !set(CURLOPT_POSTFIELDS, setup.body.data()) ||
            !set(CURLOPT_POSTFIELDSIZE_LARGE,
                 static_cast<curl_off_t>(setup.body.size()))) {
            return std::unexpected{
                make_error(error_code::io_error,
                           "could not configure the libcurl request body")};
        }
    } else if (!set(CURLOPT_HTTPGET, 1L)) {
        return std::unexpected{
            make_error(error_code::io_error,
                       "could not configure the libcurl request method")};
    }
    return status_ok();
#else
    (void)handle;
    (void)setup;
    return std::unexpected{make_error(error_code::unsupported,
                                      "libcurl support is not compiled in")};
#endif
}

auto curl_perform(curl_handle &handle) -> int {
#if REFRAIN_WITH_CURL
    if (!handle.valid()) {
        return static_cast<int>(CURLE_FAILED_INIT);
    }
    return static_cast<int>(
        curl_easy_perform(static_cast<CURL *>(handle.native())));
#else
    (void)handle;
    return 2; // CURLE_FAILED_INIT
#endif
}

auto curl_response_status(curl_handle &handle) -> result<long> {
#if REFRAIN_WITH_CURL
    if (!handle.valid()) {
        return std::unexpected{make_error(error_code::not_initialized,
                                          "libcurl handle is not initialized")};
    }
    long status{0};
    if (curl_easy_getinfo(static_cast<CURL *>(handle.native()),
                          CURLINFO_RESPONSE_CODE, &status) != CURLE_OK ||
        status <= 0 || status > 999) {
        return std::unexpected{make_error(error_code::io_error,
                                          "libcurl returned no HTTP status")};
    }
    return status;
#else
    (void)handle;
    return std::unexpected{make_error(error_code::unsupported,
                                      "libcurl support is not compiled in")};
#endif
}

auto curl_is_tls_error(int code) noexcept -> bool {
#if REFRAIN_WITH_CURL
    switch (static_cast<CURLcode>(code)) {
    case CURLE_SSL_CONNECT_ERROR:
    case CURLE_SSL_ENGINE_NOTFOUND:
    case CURLE_SSL_ENGINE_SETFAILED:
    case CURLE_SSL_CERTPROBLEM:
    case CURLE_SSL_CIPHER:
    case CURLE_PEER_FAILED_VERIFICATION:
    case CURLE_USE_SSL_FAILED:
    case CURLE_SSL_ENGINE_INITFAILED:
    case CURLE_SSL_CACERT_BADFILE:
    case CURLE_SSL_SHUTDOWN_FAILED:
    case CURLE_SSL_CRL_BADFILE:
    case CURLE_SSL_ISSUER_ERROR:
    case CURLE_SSL_PINNEDPUBKEYNOTMATCH:
    case CURLE_SSL_INVALIDCERTSTATUS:
    case CURLE_SSL_CLIENTCERT:
        return true;
    default:
        return false;
    }
#else
    (void)code;
    return false;
#endif
}

auto curl_is_timeout(int code) noexcept -> bool {
#if REFRAIN_WITH_CURL
    return static_cast<CURLcode>(code) == CURLE_OPERATION_TIMEDOUT;
#else
    (void)code;
    return false;
#endif
}

auto curl_error_text(int code) noexcept -> std::string_view {
#if REFRAIN_WITH_CURL
    const char *text{curl_easy_strerror(static_cast<CURLcode>(code))};
    return text != nullptr ? std::string_view{text}
                           : std::string_view{"libcurl error"};
#else
    (void)code;
    return "libcurl support is not compiled in";
#endif
}

} // namespace refrain::net::detail
