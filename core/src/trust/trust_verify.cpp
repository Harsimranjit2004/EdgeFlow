#include "trust/trust_verify.h"

#include "model/sha256.h"

#include <cstring>
#include <sstream>

namespace edgeflow::trust {

using edgeflow::model::ManifestData;

namespace {

bool is_ident(const std::string& value, std::size_t max_len) {
    if (value.empty() || value.size() > max_len) return false;
    for (char c : value) {
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                        (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-' ||
                        c == '/';
        if (!ok) return false;
    }
    return true;
}

ef_status_t malformed(std::string* reason, const char* message) {
    if (reason != nullptr) *reason = message;
    return EF_INVALID_ARGUMENT;
}

}  // namespace

bool valid_publisher_id(const std::string& value) {
    return is_ident(value, EF_TRUST_PUBLISHER_ID_MAX);
}

bool valid_key_id(const std::string& value) {
    return is_ident(value, EF_TRUST_KEY_ID_MAX);
}

ef_status_t parse_signed_manifest(
    const ef_signed_manifest_t* signed_manifest,
    SignedMeta* out,
    ef_trust_verdict_t* out_verdict,
    std::string* reason) {
    if (out_verdict != nullptr) *out_verdict = EF_TRUST_VERDICT_MALFORMED;
    if (reason != nullptr) *reason = "malformed signed manifest";
    if (signed_manifest == nullptr || out == nullptr) {
        return malformed(reason, "signed manifest pointer is null");
    }
    if (signed_manifest->struct_size < sizeof(ef_signed_manifest_t)) {
        return malformed(reason, "signed manifest struct_size is too small");
    }
    if (signed_manifest->struct_version != EF_TRUST_SIGNED_MANIFEST_VERSION) {
        if (reason != nullptr) *reason = "unsupported signed manifest struct_version";
        return EF_NOT_SUPPORTED;
    }
    if (signed_manifest->flags != 0) {
        return malformed(reason, "unknown critical signed manifest flag set");
    }
    if (signed_manifest->manifest == nullptr) {
        return malformed(reason, "signed manifest has no embedded manifest");
    }

    SignedMeta meta;
    meta.publisher_id = signed_manifest->publisher_id;
    if (!valid_publisher_id(meta.publisher_id)) {
        return malformed(reason, "publisher_id is missing or invalid");
    }
    if (signed_manifest->metadata_version < 1) {
        return malformed(reason, "metadata_version must be >= 1");
    }
    if (signed_manifest->rollback_epoch < 1) {
        return malformed(reason, "rollback_epoch must be >= 1");
    }
    if (signed_manifest->issued_at_unix < 0 || signed_manifest->expires_at_unix <= 0 ||
        signed_manifest->expires_at_unix <= signed_manifest->issued_at_unix) {
        return malformed(reason, "signed metadata freshness window is invalid");
    }
    meta.metadata_version = signed_manifest->metadata_version;
    meta.rollback_epoch = signed_manifest->rollback_epoch;
    meta.issued_at_unix = signed_manifest->issued_at_unix;
    meta.expires_at_unix = signed_manifest->expires_at_unix;

    std::string manifest_error;
    const ef_status_t manifest_status = edgeflow::model::manifest_from_public(
        signed_manifest->manifest, &meta.manifest, &manifest_error);
    if (manifest_status != EF_OK) {
        if (out_verdict != nullptr) *out_verdict = EF_TRUST_VERDICT_MALFORMED;
        if (reason != nullptr) {
            *reason = manifest_error.empty() ? "embedded manifest is malformed" : manifest_error;
        }
        return manifest_status;
    }

    if (signed_manifest->signatures == nullptr ||
        signed_manifest->signature_count == 0 ||
        signed_manifest->signature_count > EF_TRUST_MAX_SIGNATURES) {
        return malformed(reason, "signature envelope is missing or has an unsupported count");
    }
    for (std::uint32_t index = 0; index < signed_manifest->signature_count; ++index) {
        const ef_trust_signature_t& source = signed_manifest->signatures[index];
        if (source.struct_size < sizeof(ef_trust_signature_t)) {
            return malformed(reason, "signature struct is too small");
        }
        if (source.struct_version != EF_TRUST_SIGNATURE_VERSION) {
            if (reason != nullptr) *reason = "unsupported signature struct_version";
            return EF_NOT_SUPPORTED;
        }
        if (source.flags != 0) {
            return malformed(reason, "unknown critical signature flag set");
        }
        if (source.algorithm == nullptr || std::strcmp(source.algorithm, "ed25519") != 0) {
            if (out_verdict != nullptr) *out_verdict = EF_TRUST_VERDICT_UNSUPPORTED_ALGORITHM;
            if (reason != nullptr) *reason = "unsupported signature algorithm";
            return EF_NOT_SUPPORTED;
        }
        SignatureData signature;
        signature.key_id = source.key_id;
        if (!valid_key_id(signature.key_id)) {
            return malformed(reason, "signature key_id is missing or invalid");
        }
        signature.algorithm = source.algorithm;
        std::memcpy(signature.signature.data(), source.signature, EF_TRUST_SIGNATURE_SIZE);
        meta.signatures.push_back(std::move(signature));
    }

    *out = std::move(meta);
    return EF_OK;
}

std::string build_signed_payload(const SignedMeta& meta) {
    std::ostringstream out;
    out << "edgeflow.signed.manifest.v1\n";
    out << "publisher_id=" << meta.publisher_id << "\n";
    out << "metadata_version=" << meta.metadata_version << "\n";
    out << "rollback_epoch=" << meta.rollback_epoch << "\n";
    out << "issued_at=" << meta.issued_at_unix << "\n";
    out << "expires_at=" << meta.expires_at_unix << "\n";
    out << "manifest_sha256=" << meta.manifest.digest << "\n";
    out << edgeflow::model::canonical_manifest_bytes(meta.manifest);
    return out.str();
}

std::string metadata_digest_hex(const SignedMeta& meta) {
    const std::string payload = build_signed_payload(meta);
    edgeflow::model::Sha256 hasher;
    hasher.update(payload.data(), payload.size());
    return hasher.hex_digest();
}

}  // namespace edgeflow::trust
