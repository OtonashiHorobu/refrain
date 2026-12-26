// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#pragma once

#include <refrain/core/error.hpp>

#include <array>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>

namespace refrain::data {

// Pure ML-DSA-65 (FIPS 204) detached signatures for signed `.rfmod`
// manifests.
//
// The detached signature covers the canonical serialization of a mod's
// `manifest.toml` (`[signature] scheme = "ml-dsa-65"`); per-file integrity
// stays BLAKE3 (checksum.hpp). This header is the narrow crypto boundary:
// OpenSSL's EVP API and default provider are an implementation detail of
// `src/data/signature.cpp`, so no `<openssl/...>` type, macro or include
// leaks into the public headers or the installed SDK.
//
// Key and signature encodings are the raw FIPS 204 byte strings:
//  - public key (`pk`): 1952 bytes;
//  - secret key (`sk`): the expanded 4032-byte FIPS 204 secret key;
//  - signature: 3309 bytes of pure ML-DSA-65 with an empty context string;
//  - seed: 32 bytes, the FIPS 204 key-generation seed.
//
// `keypair_from_seed()` deterministically expands the 32-byte seed into the
// public and expanded secret key (`sk`); `parse_secret_key_hex()` accepts the
// expanded 4032-byte secret key and asks OpenSSL to decode it, which rejects a
// corrupted key whose embedded public-key hash does not match the public key
// derived from its secret polynomials.
//
// Determinism: signing sets OpenSSL's deterministic ML-DSA parameter
// (`OSSL_SIGNATURE_PARAM_DETERMINISTIC`), so signing the same message with the
// same key always yields the same 3309 bytes. This keeps packaging
// reproducible and content-addressable.
//
// Secret-key zeroization: `ml_dsa_65_secret_key` wipes its bytes with
// `OPENSSL_cleanse()` in its destructor. Copies and moved-from objects each own
// their own storage and are likewise wiped on destruction, so no object leaves
// live secret material behind in freed memory. Zeroization is not observable
// through the API; `test/data/test_signature.cpp` pins the documented
// semantics (destination-independent copies + the value remaining usable until
// destruction) instead.
//
// No exceptions, no RTTI, errors are `refrain::result` values.

/// Raw ML-DSA-65 byte sizes (FIPS 204).
inline constexpr std::size_t ml_dsa_65_public_key_size{1952};
inline constexpr std::size_t ml_dsa_65_secret_key_size{4032};
inline constexpr std::size_t ml_dsa_65_signature_size{3309};
inline constexpr std::size_t ml_dsa_65_seed_size{32};

/// A 32-byte ML-DSA-65 key-generation seed.
using ml_dsa_65_seed = std::array<std::byte, ml_dsa_65_seed_size>;

/// An ML-DSA-65 public key (FIPS 204 `pk`, 1952 bytes).
struct ml_dsa_65_public_key {
    std::array<std::byte, ml_dsa_65_public_key_size> bytes{};
};

/// An ML-DSA-65 expanded secret key (FIPS 204 `sk`, 4032 bytes).
/// The destructor zeroizes `bytes`.
struct ml_dsa_65_secret_key {
    std::array<std::byte, ml_dsa_65_secret_key_size> bytes{};

    ml_dsa_65_secret_key() = default;
    ml_dsa_65_secret_key(const ml_dsa_65_secret_key &) = default;
    ml_dsa_65_secret_key &operator=(const ml_dsa_65_secret_key &) = default;
    ml_dsa_65_secret_key(ml_dsa_65_secret_key &&) = default;
    ml_dsa_65_secret_key &operator=(ml_dsa_65_secret_key &&) = default;
    ~ml_dsa_65_secret_key();
};

/// A detached pure ML-DSA-65 signature (3309 bytes).
using signature = std::array<std::byte, ml_dsa_65_signature_size>;

/// A derived ML-DSA-65 keypair. `secret_key` is wiped on destruction.
struct ml_dsa_65_keypair {
    ml_dsa_65_public_key public_key;
    ml_dsa_65_secret_key secret_key;
};

/// One-time process-wide OpenSSL default-provider initialization.
///
/// The primitives below initialize the default provider lazily on first use,
/// so calling this eagerly is optional: it exists so a host (e.g.
/// `refrain-tools mods verify`) can fail fast and report the error through its
/// own diagnostics. Returns `not_initialized` when the OpenSSL default
/// provider cannot be loaded.
[[nodiscard]] auto initialize() -> status;

/// Parse a 3904-character hex public key (1952 bytes). Fails with
/// `invalid_argument` for a wrong length or non-hex characters (uppercase is
/// accepted).
[[nodiscard]] auto parse_public_key_hex(std::string_view hex)
    -> result<ml_dsa_65_public_key>;

/// Parse an 8064-character hex expanded secret key (4032 bytes). Fails with
/// `invalid_argument` for a wrong length, non-hex characters, or a key OpenSSL
/// rejects (for example a corrupted key whose embedded public-key hash does
/// not match the public key derived from its secret polynomials);
/// `not_initialized` propagates when the provider is unavailable.
[[nodiscard]] auto parse_secret_key_hex(std::string_view hex)
    -> result<ml_dsa_65_secret_key>;

/// Parse a 6618-character hex detached signature (3309 bytes). Fails with
/// `invalid_argument` for a wrong length or non-hex characters.
[[nodiscard]] auto parse_signature_hex(std::string_view hex)
    -> result<signature>;

/// Parse a 64-character hex ML-DSA-65 seed (32 bytes).
///
/// This is the signing-tool input format: callers derive the keypair with
/// `keypair_from_seed()`. Fails with `invalid_argument` for a wrong length or
/// non-hex characters; no random key generation is provided (key material is
/// always supplied by the caller).
[[nodiscard]] auto parse_seed_hex(std::string_view hex)
    -> result<ml_dsa_65_seed>;

/// Lowercase hex (3904 characters) of a public key.
[[nodiscard]] auto to_hex(const ml_dsa_65_public_key &key) -> std::string;

/// Lowercase hex (8064 characters) of a secret key.
///
/// The result is live secret material; only use it for key storage/backup and
/// never log it.
[[nodiscard]] auto to_hex(const ml_dsa_65_secret_key &key) -> std::string;

/// Lowercase hex (6618 characters) of a detached signature.
[[nodiscard]] auto to_hex(const signature &sig) -> std::string;

/// Derive a keypair deterministically from a 32-byte seed. Fails with
/// `not_initialized` if the OpenSSL default provider is unavailable, or
/// `unknown` on an unexpected EVP failure.
[[nodiscard]] auto keypair_from_seed(const ml_dsa_65_seed &seed)
    -> result<ml_dsa_65_keypair>;

/// Sign `message` with `secret_key` (pure ML-DSA-65, deterministic, empty
/// context).
///
/// Fails with `invalid_argument` when `secret_key` is not a valid expanded
/// ML-DSA-65 secret key, `not_initialized` when the OpenSSL default provider
/// is unavailable, and `unknown` on an unexpected EVP failure. A successful
/// signature verifies under the public key paired with the secret key.
[[nodiscard]] auto sign(std::span<const std::byte> message,
                        const ml_dsa_65_secret_key &secret_key)
    -> result<signature>;

/// Verify a detached signature over `message` with `public_key`.
///
/// Returns `parse_error` for an invalid signature (wrong key, wrong message,
/// tampered signature bytes or an invalid public key), and `not_initialized`
/// if the OpenSSL default provider is unavailable.
[[nodiscard]] auto verify(std::span<const std::byte> message,
                          const signature &sig,
                          const ml_dsa_65_public_key &public_key) -> status;

} // namespace refrain::data
