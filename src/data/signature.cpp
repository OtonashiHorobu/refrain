// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/data/signature.hpp>

#include <refrain/data/checksum.hpp>

#include <openssl/core_names.h>
#include <openssl/crypto.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/params.h>
#include <openssl/provider.h>

#include <array>
#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace refrain::data {
namespace {

// The fixed sizes are part of the manifest signature format; fail the build
// if a type or OpenSSL parameter ever disagrees.
static_assert(ml_dsa_65_public_key_size == 1952U);
static_assert(ml_dsa_65_secret_key_size == 4032U);
static_assert(ml_dsa_65_signature_size == 3309U);
static_assert(ml_dsa_65_seed_size == 32U);
static_assert(sizeof(ml_dsa_65_public_key::bytes) == ml_dsa_65_public_key_size);
static_assert(sizeof(ml_dsa_65_secret_key::bytes) == ml_dsa_65_secret_key_size);
static_assert(sizeof(signature) == ml_dsa_65_signature_size);
static_assert(sizeof(ml_dsa_65_seed) == ml_dsa_65_seed_size);
static_assert(EVP_PKEY_ML_DSA_65 != 0);

constexpr std::string_view algorithm_name{"ML-DSA-65"};

struct pkey_deleter {
    void operator()(EVP_PKEY *key) const noexcept { EVP_PKEY_free(key); }
};

struct pkey_context_deleter {
    void operator()(EVP_PKEY_CTX *context) const noexcept {
        EVP_PKEY_CTX_free(context);
    }
};

struct signature_deleter {
    void operator()(EVP_SIGNATURE *algorithm) const noexcept {
        EVP_SIGNATURE_free(algorithm);
    }
};

using pkey_ptr = std::unique_ptr<EVP_PKEY, pkey_deleter>;
using pkey_context_ptr = std::unique_ptr<EVP_PKEY_CTX, pkey_context_deleter>;
using signature_ptr = std::unique_ptr<EVP_SIGNATURE, signature_deleter>;

// `OSSL_PROVIDER_load` is idempotent and process-wide; a function-local
// static is initialized exactly once even if several threads race on the
// first call (C++11 thread-safe static initialization). The provider handle
// stays loaded for the process lifetime so a static destructor cannot unload
// the provider while another translation unit's static object still uses it.
// We cache the outcome so the result-returning entry points can report
// `not_initialized`.
[[nodiscard]] auto provider_ready() noexcept -> bool {
    static const bool ready{
        [] { return OSSL_PROVIDER_load(nullptr, "default") != nullptr; }()};
    return ready;
}

// Clear OpenSSL's thread-local error queue after a failed operation. The
// queue would otherwise accumulate stale entries that the next unrelated
// OpenSSL caller could observe.
void clear_openssl_errors() noexcept { ERR_clear_error(); }

[[nodiscard]] auto provider_error() -> error {
    return make_error(
        error_code::not_initialized,
        "OpenSSL default provider initialization failed; ML-DSA-65 "
        "primitives are unavailable");
}

[[nodiscard]] auto as_unsigned(const std::byte *bytes) noexcept -> const
    unsigned char * {
    return reinterpret_cast<const unsigned char *>(bytes);
}

[[nodiscard]] auto as_unsigned(std::byte *bytes) noexcept -> unsigned char * {
    return reinterpret_cast<unsigned char *>(bytes);
}

// `std::span<const std::byte>{}` may carry a null `data()`; EVP input
// parameters must never receive a null pointer, so an empty message borrows
// the address of a zero byte instead.
[[nodiscard]] auto message_bytes(std::span<const std::byte> message) noexcept
    -> const unsigned char * {
    static constexpr unsigned char empty_message{0};
    return message.empty() ? &empty_message : as_unsigned(message.data());
}

[[nodiscard]] constexpr auto hex_nibble(char character) noexcept -> int {
    if (character >= '0' && character <= '9') {
        return character - '0';
    }
    if (character >= 'a' && character <= 'f') {
        return character - 'a' + 10;
    }
    if (character >= 'A' && character <= 'F') {
        return character - 'A' + 10;
    }
    return -1;
}

template <std::size_t size>
[[nodiscard]] auto decode_hex(std::string_view hex,
                              std::array<std::byte, size> &out,
                              std::string_view length_error,
                              std::string_view character_error) -> status {
    if (hex.size() != size * 2U) {
        return std::unexpected{
            make_error(error_code::invalid_argument, length_error)};
    }
    for (std::size_t index{0}; index < size; ++index) {
        const auto high{hex_nibble(hex[2U * index])};
        const auto low{hex_nibble(hex[2U * index + 1U])};
        if (high < 0 || low < 0) {
            return std::unexpected{
                make_error(error_code::invalid_argument, character_error)};
        }
        out[index] = static_cast<std::byte>((high << 4) | low);
    }
    return status_ok();
}

[[nodiscard]] auto from_raw_public_key(const ml_dsa_65_public_key &public_key)
    -> pkey_ptr {
    pkey_context_ptr context{
        EVP_PKEY_CTX_new_from_name(nullptr, algorithm_name.data(), nullptr)};
    if (!context) {
        return {};
    }
    if (EVP_PKEY_fromdata_init(context.get()) <= 0) {
        clear_openssl_errors();
        return {};
    }
    void *bytes{
        const_cast<void *>(static_cast<const void *>(public_key.bytes.data()))};
    OSSL_PARAM params[] = {
        OSSL_PARAM_construct_octet_string(OSSL_PKEY_PARAM_PUB_KEY, bytes,
                                          public_key.bytes.size()),
        OSSL_PARAM_construct_end()};
    EVP_PKEY *raw{nullptr};
    if (EVP_PKEY_fromdata(context.get(), &raw, EVP_PKEY_PUBLIC_KEY, params) <=
        0) {
        clear_openssl_errors();
        return {};
    }
    pkey_ptr key{raw};
    return key;
}

[[nodiscard]] auto from_raw_secret_key(const ml_dsa_65_secret_key &secret_key)
    -> pkey_ptr {
    pkey_context_ptr context{
        EVP_PKEY_CTX_new_from_name(nullptr, algorithm_name.data(), nullptr)};
    if (!context) {
        return {};
    }
    if (EVP_PKEY_fromdata_init(context.get()) <= 0) {
        clear_openssl_errors();
        return {};
    }
    void *bytes{
        const_cast<void *>(static_cast<const void *>(secret_key.bytes.data()))};
    OSSL_PARAM params[] = {
        OSSL_PARAM_construct_octet_string(OSSL_PKEY_PARAM_PRIV_KEY, bytes,
                                          secret_key.bytes.size()),
        OSSL_PARAM_construct_end()};
    EVP_PKEY *raw{nullptr};
    // `EVP_PKEY_KEYPAIR` with a private key only lets OpenSSL decode the
    // expanded secret key and derive its public half; a corrupted key whose
    // embedded public-key hash disagrees with the derived public key is
    // rejected by the provider.
    if (EVP_PKEY_fromdata(context.get(), &raw, EVP_PKEY_KEYPAIR, params) <= 0) {
        clear_openssl_errors();
        return {};
    }
    pkey_ptr key{raw};
    return key;
}

[[nodiscard]] auto fetch_algorithm() -> signature_ptr {
    signature_ptr algorithm{
        EVP_SIGNATURE_fetch(nullptr, algorithm_name.data(), nullptr)};
    if (!algorithm) {
        clear_openssl_errors();
    }
    return algorithm;
}

} // namespace

ml_dsa_65_secret_key::~ml_dsa_65_secret_key() {
    // No live secret material may survive destruction of the key object
    // (`OPENSSL_cleanse` is a compiler-barrier-protected wipe and does not
    // depend on provider initialization).
    OPENSSL_cleanse(bytes.data(), bytes.size());
}

auto initialize() -> status {
    if (!provider_ready()) {
        clear_openssl_errors();
        return std::unexpected{provider_error()};
    }
    return status_ok();
}

auto parse_public_key_hex(std::string_view hex)
    -> result<ml_dsa_65_public_key> {
    ml_dsa_65_public_key key{};
    const auto decoded{
        decode_hex(hex, key.bytes,
                   "ML-DSA-65 public key must be 1952 bytes (3904 hexadecimal "
                   "characters)",
                   "ML-DSA-65 public key must be hexadecimal characters only")};
    if (!decoded) {
        return std::unexpected{decoded.error()};
    }
    return key;
}

auto parse_secret_key_hex(std::string_view hex)
    -> result<ml_dsa_65_secret_key> {
    ml_dsa_65_secret_key key{};
    const auto decoded{
        decode_hex(hex, key.bytes,
                   "ML-DSA-65 secret key must be 4032 bytes (8064 hexadecimal "
                   "characters)",
                   "ML-DSA-65 secret key must be hexadecimal characters only")};
    if (!decoded) {
        return std::unexpected{decoded.error()};
    }
    if (!provider_ready()) {
        clear_openssl_errors();
        return std::unexpected{provider_error()};
    }
    // Decode the expanded FIPS 204 key through OpenSSL: it checks that the
    // embedded public-key hash matches the public key derived from the secret
    // polynomials and rejects malformed encodings instead of deferring the
    // failure to signing.
    if (!from_raw_secret_key(key)) {
        return std::unexpected{make_error(
            error_code::invalid_argument,
            "ML-DSA-65 secret key is not a valid expanded FIPS 204 key")};
    }
    return key;
}

auto parse_signature_hex(std::string_view hex) -> result<signature> {
    signature sig{};
    const auto decoded{decode_hex(
        hex, sig,
        "ML-DSA-65 signature must be 3309 bytes (6618 hexadecimal characters)",
        "ML-DSA-65 signature must be hexadecimal characters only")};
    if (!decoded) {
        return std::unexpected{decoded.error()};
    }
    return sig;
}

auto parse_seed_hex(std::string_view hex) -> result<ml_dsa_65_seed> {
    ml_dsa_65_seed seed{};
    const auto decoded{decode_hex(
        hex, seed,
        "ML-DSA-65 seed must be 32 bytes (64 hexadecimal characters)",
        "ML-DSA-65 seed must be hexadecimal characters only")};
    if (!decoded) {
        return std::unexpected{decoded.error()};
    }
    return seed;
}

auto to_hex(const ml_dsa_65_public_key &key) -> std::string {
    return to_hex(std::span<const std::byte>{key.bytes});
}

auto to_hex(const ml_dsa_65_secret_key &key) -> std::string {
    return to_hex(std::span<const std::byte>{key.bytes});
}

auto to_hex(const signature &sig) -> std::string {
    return to_hex(std::span<const std::byte>{sig});
}

auto keypair_from_seed(const ml_dsa_65_seed &seed)
    -> result<ml_dsa_65_keypair> {
    if (!provider_ready()) {
        clear_openssl_errors();
        return std::unexpected{provider_error()};
    }
    pkey_context_ptr context{
        EVP_PKEY_CTX_new_from_name(nullptr, algorithm_name.data(), nullptr)};
    if (!context || EVP_PKEY_keygen_init(context.get()) <= 0) {
        clear_openssl_errors();
        return std::unexpected{make_error(
            error_code::unknown,
            "ML-DSA-65 key generation context could not be initialized")};
    }
    void *bytes{const_cast<void *>(static_cast<const void *>(seed.data()))};
    OSSL_PARAM params[] = {OSSL_PARAM_construct_octet_string(
                               OSSL_PKEY_PARAM_ML_DSA_SEED, bytes, seed.size()),
                           OSSL_PARAM_construct_end()};
    if (EVP_PKEY_CTX_set_params(context.get(), params) <= 0) {
        clear_openssl_errors();
        return std::unexpected{
            make_error(error_code::unknown,
                       "ML-DSA-65 seed parameter was not accepted by OpenSSL")};
    }
    EVP_PKEY *raw{nullptr};
    if (EVP_PKEY_keygen(context.get(), &raw) <= 0) {
        clear_openssl_errors();
        return std::unexpected{make_error(
            error_code::unknown,
            "OpenSSL failed to derive an ML-DSA-65 keypair from the seed")};
    }
    pkey_ptr derived{raw};
    ml_dsa_65_keypair pair{};
    std::size_t public_length{0};
    std::size_t secret_length{0};
    if (EVP_PKEY_get_octet_string_param(
            derived.get(), OSSL_PKEY_PARAM_PUB_KEY,
            as_unsigned(pair.public_key.bytes.data()),
            pair.public_key.bytes.size(), &public_length) <= 0 ||
        public_length != pair.public_key.bytes.size()) {
        clear_openssl_errors();
        return std::unexpected{make_error(
            error_code::unknown,
            "OpenSSL returned an unexpected ML-DSA-65 public key encoding")};
    }
    if (EVP_PKEY_get_octet_string_param(
            derived.get(), OSSL_PKEY_PARAM_PRIV_KEY,
            as_unsigned(pair.secret_key.bytes.data()),
            pair.secret_key.bytes.size(), &secret_length) <= 0 ||
        secret_length != pair.secret_key.bytes.size()) {
        clear_openssl_errors();
        return std::unexpected{make_error(
            error_code::unknown,
            "OpenSSL returned an unexpected ML-DSA-65 secret key encoding")};
    }
    return pair;
}

auto sign(std::span<const std::byte> message,
          const ml_dsa_65_secret_key &secret_key) -> result<signature> {
    if (!provider_ready()) {
        clear_openssl_errors();
        return std::unexpected{provider_error()};
    }
    auto key{from_raw_secret_key(secret_key)};
    if (!key) {
        return std::unexpected{make_error(
            error_code::invalid_argument,
            "ML-DSA-65 secret key is not a valid expanded FIPS 204 key")};
    }
    auto algorithm{fetch_algorithm()};
    if (!algorithm) {
        return std::unexpected{
            make_error(error_code::unknown,
                       "OpenSSL ML-DSA-65 signature algorithm is unavailable")};
    }
    pkey_context_ptr context{
        EVP_PKEY_CTX_new_from_pkey(nullptr, key.get(), nullptr)};
    if (!context) {
        clear_openssl_errors();
        return std::unexpected{
            make_error(error_code::unknown,
                       "ML-DSA-65 signing context could not be allocated")};
    }
    int deterministic{1};
    OSSL_PARAM params[] = {
        OSSL_PARAM_construct_int(OSSL_SIGNATURE_PARAM_DETERMINISTIC,
                                 &deterministic),
        OSSL_PARAM_construct_end()};
    if (EVP_PKEY_sign_message_init(context.get(), algorithm.get(), params) <=
        0) {
        clear_openssl_errors();
        return std::unexpected{make_error(
            error_code::unknown,
            "OpenSSL could not initialize deterministic ML-DSA-65 signing")};
    }
    signature output{};
    std::size_t length{output.size()};
    if (EVP_PKEY_sign(context.get(), as_unsigned(output.data()), &length,
                      message_bytes(message), message.size()) <= 0 ||
        length != output.size()) {
        clear_openssl_errors();
        return std::unexpected{make_error(
            error_code::unknown, "OpenSSL failed to produce an ML-DSA-65 "
                                 "signature")};
    }
    return output;
}

auto verify(std::span<const std::byte> message, const signature &sig,
            const ml_dsa_65_public_key &public_key) -> status {
    if (!provider_ready()) {
        clear_openssl_errors();
        return std::unexpected{provider_error()};
    }
    auto key{from_raw_public_key(public_key)};
    if (!key) {
        return std::unexpected{make_error(
            error_code::parse_error,
            "ML-DSA-65 public key is not a valid FIPS 204 encoding")};
    }
    auto algorithm{fetch_algorithm()};
    if (!algorithm) {
        return std::unexpected{
            make_error(error_code::unknown,
                       "OpenSSL ML-DSA-65 signature algorithm is unavailable")};
    }
    pkey_context_ptr context{
        EVP_PKEY_CTX_new_from_pkey(nullptr, key.get(), nullptr)};
    if (!context) {
        clear_openssl_errors();
        return std::unexpected{make_error(
            error_code::unknown,
            "ML-DSA-65 verification context could not be allocated")};
    }
    if (EVP_PKEY_verify_message_init(context.get(), algorithm.get(), nullptr) <=
        0) {
        clear_openssl_errors();
        return std::unexpected{
            make_error(error_code::unknown,
                       "OpenSSL could not initialize ML-DSA-65 verification")};
    }
    const auto verified{EVP_PKEY_verify(context.get(), as_unsigned(sig.data()),
                                        sig.size(), message_bytes(message),
                                        message.size())};
    if (verified != 1) {
        clear_openssl_errors();
        return std::unexpected{make_error(
            error_code::parse_error,
            "ML-DSA-65 signature verification failed (wrong key, message or "
            "signature)")};
    }
    return status_ok();
}

} // namespace refrain::data
