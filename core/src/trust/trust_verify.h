#pragma once

#include <edgeflow/ef_trust.h>

#include "model/model_manifest.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace edgeflow::trust {

using edgeflow::model::ManifestData;

struct SignatureData {
    std::string key_id;
    std::string algorithm;
    std::array<std::uint8_t, EF_TRUST_SIGNATURE_SIZE> signature{};
};

struct SignedMeta {
    ManifestData manifest;
    std::string publisher_id;
    std::uint64_t metadata_version = 0;
    std::uint64_t rollback_epoch = 0;
    std::int64_t issued_at_unix = 0;
    std::int64_t expires_at_unix = 0;
    std::vector<SignatureData> signatures;
};

// Validates the signed envelope and its embedded M1 manifest. On failure fills
// `out_verdict` (MALFORMED / UNSUPPORTED_ALGORITHM) and `reason`, returning
// EF_INVALID_ARGUMENT or EF_NOT_SUPPORTED. Null argument pointers are reported
// as EF_INVALID_ARGUMENT.
ef_status_t parse_signed_manifest(
    const ef_signed_manifest_t* signed_manifest,
    SignedMeta* out,
    ef_trust_verdict_t* out_verdict,
    std::string* reason);

// Canonical signed bytes (ADR-0019).
std::string build_signed_payload(const SignedMeta& meta);

// SHA-256 hex of the canonical signed payload (metadata digest).
std::string metadata_digest_hex(const SignedMeta& meta);

bool valid_publisher_id(const std::string& value);
bool valid_key_id(const std::string& value);

}  // namespace edgeflow::trust
