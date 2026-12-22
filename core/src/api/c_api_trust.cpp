#include <edgeflow/edgeflow.h>

#include "api/model_handles.h"
#include "error/error.h"
#include "error/exception_boundary.h"
#include "trust/archive.h"
#include "trust/ed25519.h"
#include "trust/integrity.h"
#include "trust/trust_store.h"
#include "trust/trust_verify.h"

#include <atomic>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <string>

namespace {

using edgeflow::model::ManifestData;
using edgeflow::model::ModelKey;
using edgeflow::model::ModelRegistry;
using edgeflow::model::Record;
using edgeflow::trust::Extraction;
using edgeflow::trust::TrustStore;

std::mutex g_store_mutex;
std::atomic<std::uint64_t> g_next_store_token{0x200000000ull};
std::map<std::uintptr_t, std::shared_ptr<TrustStore>> g_stores;

std::uintptr_t token_key(const ef_trust_store_t* handle) {
    return reinterpret_cast<std::uintptr_t>(handle);
}

std::shared_ptr<TrustStore> lookup_store(ef_trust_store_t* handle) {
    if (handle == nullptr) return nullptr;
    std::lock_guard<std::mutex> lock(g_store_mutex);
    const auto it = g_stores.find(token_key(handle));
    if (it == g_stores.end()) return nullptr;
    return it->second;
}

ef_status_t return_status(ef_status_t status, const std::string& error) {
    if (status != EF_OK) {
        edgeflow::error::set(status, error.empty() ? nullptr : error.c_str());
    }
    return status;
}

bool valid_record_out(const ef_model_record_t* out) {
    return out != nullptr && out->struct_size >= sizeof(ef_model_record_t) &&
           out->struct_version == EF_MODEL_RECORD_VERSION;
}

bool valid_verdict_out(const ef_trust_verdict_report_t* report) {
    return report != nullptr &&
           report->struct_size >= sizeof(ef_trust_verdict_report_t) &&
           report->struct_version == EF_TRUST_VERDICT_VERSION;
}

std::string verdict_name(ef_trust_verdict_t verdict) {
    switch (verdict) {
        case EF_TRUST_VERDICT_TRUSTED: return "trusted";
        case EF_TRUST_VERDICT_UNTRUSTED: return "untrusted";
        case EF_TRUST_VERDICT_MALFORMED: return "malformed";
        case EF_TRUST_VERDICT_UNKNOWN_KEY: return "unknown_key";
        case EF_TRUST_VERDICT_REVOKED: return "revoked";
        case EF_TRUST_VERDICT_EXPIRED: return "expired";
        case EF_TRUST_VERDICT_NOT_YET_VALID: return "not_yet_valid";
        case EF_TRUST_VERDICT_THRESHOLD_FAILED: return "threshold_failed";
        case EF_TRUST_VERDICT_REPLAY: return "replay";
        case EF_TRUST_VERDICT_CONFLICT: return "conflict";
        case EF_TRUST_VERDICT_ROLLBACK_REJECTED: return "rollback_rejected";
        case EF_TRUST_VERDICT_CLOCK_ROLLBACK: return "clock_rollback";
        case EF_TRUST_VERDICT_UNSUPPORTED_ALGORITHM: return "unsupported_algorithm";
        case EF_TRUST_VERDICT_POLICY_REJECTED: return "policy_rejected";
        default: return "unknown";
    }
}

}  // namespace

extern "C" EF_API ef_status_t ef_trust_signed_payload(
    const ef_signed_manifest_t* signed_manifest,
    char* out_payload,
    size_t out_capacity,
    size_t* out_size) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_payload == nullptr || out_size == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "payload output is null");
        }
        edgeflow::trust::SignedMeta meta;
        ef_trust_verdict_t verdict = EF_TRUST_VERDICT_MALFORMED;
        std::string reason;
        const ef_status_t status =
            edgeflow::trust::parse_signed_manifest(signed_manifest, &meta, &verdict, &reason);
        if (status != EF_OK) return return_status(status, reason);
        const std::string payload = edgeflow::trust::build_signed_payload(meta);
        *out_size = payload.size();
        if (out_capacity < payload.size()) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "payload buffer is too small");
        }
        std::memcpy(out_payload, payload.data(), payload.size());
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_trust_verify_ed25519(
    const uint8_t public_key[EF_TRUST_PUBLIC_KEY_SIZE],
    const uint8_t* message,
    size_t message_size,
    const uint8_t signature[EF_TRUST_SIGNATURE_SIZE],
    uint32_t* out_valid) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (public_key == nullptr || signature == nullptr || out_valid == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "ed25519 verify argument is null");
        }
        if (message == nullptr && message_size != 0) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "message is null with non-zero size");
        }
        *out_valid = edgeflow::trust::verify_ed25519(
                         public_key, message, message_size, signature)
                         ? 1u
                         : 0u;
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_trust_store_create(
    const ef_trust_store_config_t* config,
    ef_trust_store_t** out_store) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_store == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "trust store output is null");
        }
        *out_store = nullptr;
        std::string error;
        std::shared_ptr<TrustStore> store;
        const ef_status_t status = TrustStore::create(config, &store, &error);
        if (status != EF_OK) return return_status(status, error);
        std::lock_guard<std::mutex> lock(g_store_mutex);
        auto* token = reinterpret_cast<ef_trust_store_t*>(
            static_cast<std::uintptr_t>(g_next_store_token.fetch_add(1)));
        g_stores[token_key(token)] = std::move(store);
        *out_store = token;
        return EF_OK;
    });
}

extern "C" EF_API void ef_trust_store_destroy(ef_trust_store_t* store) {
    (void)edgeflow::error::boundary([&]() -> ef_status_t {
        if (store == nullptr) return EF_OK;
        std::lock_guard<std::mutex> lock(g_store_mutex);
        const auto it = g_stores.find(token_key(store));
        if (it == g_stores.end()) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "invalid or released trust store handle");
        }
        g_stores.erase(it);
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_trust_store_update_roots(
    ef_trust_store_t* store,
    const ef_trust_key_t* keys,
    uint32_t key_count,
    uint32_t min_signatures) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        auto handle = lookup_store(store);
        if (!handle) return edgeflow::error::set(EF_INVALID_HANDLE, "invalid trust store handle");
        std::string error;
        const ef_status_t status =
            handle->update_roots(keys, key_count, min_signatures, &error);
        return return_status(status, error);
    });
}

extern "C" EF_API ef_status_t ef_trust_store_reset_state(
    ef_trust_store_t* store,
    uint32_t flags,
    uint64_t* out_prev_metadata_version,
    uint64_t* out_prev_rollback_epoch) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        auto handle = lookup_store(store);
        if (!handle) return edgeflow::error::set(EF_INVALID_HANDLE, "invalid trust store handle");
        std::string error;
        const ef_status_t status = handle->reset_state(
            flags, out_prev_metadata_version, out_prev_rollback_epoch, &error);
        return return_status(status, error);
    });
}

extern "C" EF_API ef_status_t ef_trust_store_get_state(
    ef_trust_store_t* store,
    const char* publisher_id,
    ef_trust_state_t* out_state) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        auto handle = lookup_store(store);
        if (!handle) return edgeflow::error::set(EF_INVALID_HANDLE, "invalid trust store handle");
        if (publisher_id == nullptr || publisher_id[0] == '\0') {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "publisher_id is missing");
        }
        if (out_state == nullptr || out_state->struct_size < sizeof(ef_trust_state_t)) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "trust state output is invalid");
        }
        if (out_state->struct_version != EF_TRUST_STATE_VERSION) {
            return edgeflow::error::set(EF_NOT_SUPPORTED, "unsupported trust state output version");
        }
        std::string error;
        const ef_status_t status = handle->get_state(publisher_id, out_state, &error);
        return return_status(status, error);
    });
}

extern "C" EF_API ef_status_t ef_trust_verify_manifest(
    ef_trust_store_t* store,
    const ef_signed_manifest_t* signed_manifest,
    int64_t now_unix,
    ef_trust_verdict_report_t* out_verdict) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        auto handle = lookup_store(store);
        if (!handle) return edgeflow::error::set(EF_INVALID_HANDLE, "invalid trust store handle");
        if (signed_manifest == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "signed manifest is null");
        }
        if (!valid_verdict_out(out_verdict)) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "verdict output is invalid");
        }
        std::string error;
        ManifestData manifest;
        const ef_status_t status =
            handle->verify(signed_manifest, now_unix, out_verdict, &manifest, &error);
        return return_status(status, error);
    });
}

extern "C" EF_API ef_status_t ef_integrity_verify_file(
    const char* path,
    uint64_t expected_size,
    const char* expected_sha256,
    ef_integrity_result_t* out_result) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (path == nullptr || path[0] == '\0' || expected_sha256 == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "integrity verify argument is missing");
        }
        if (out_result == nullptr || out_result->struct_size < sizeof(ef_integrity_result_t)) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "integrity result output is invalid");
        }
        if (out_result->struct_version != EF_INTEGRITY_RESULT_VERSION) {
            return edgeflow::error::set(EF_NOT_SUPPORTED, "unsupported integrity result version");
        }
        std::string error;
        const ef_status_t status = edgeflow::trust::verify_file_integrity(
            path, expected_size, expected_sha256, out_result, &error);
        return return_status(status, error);
    });
}

extern "C" EF_API ef_status_t ef_model_import_signed(
    ef_model_registry_t* registry,
    ef_trust_store_t* trust_store,
    const ef_signed_manifest_t* signed_manifest,
    const ef_capability_snapshot_t* snapshot,
    const char* source_path,
    uint32_t flags,
    int64_t now_unix,
    ef_trust_verdict_report_t* out_verdict,
    ef_model_record_t* out_record) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        auto registry_handle = edgeflow::api::acquire_model_registry(registry);
        if (!registry_handle) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "invalid model registry handle");
        }
        auto store_handle = lookup_store(trust_store);
        if (!store_handle) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "invalid trust store handle");
        }
        if (signed_manifest == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "signed manifest is null");
        }
        if (source_path == nullptr || source_path[0] == '\0') {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "source_path is missing");
        }
        if ((flags & ~EF_MODEL_IMPORT_SOURCE_ARCHIVE_TAR) != 0) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "unknown import source flag set");
        }
        if (!valid_verdict_out(out_verdict) || !valid_record_out(out_record)) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT,
                                        "verdict or record output is null or invalid");
        }

        // 1. Signed metadata verification + freshness/rollback policy.
        std::string error;
        ManifestData manifest;
        ef_status_t status =
            store_handle->verify(signed_manifest, now_unix, out_verdict, &manifest, &error);
        if (status != EF_OK) return return_status(status, error);
        if (out_verdict->verdict != EF_TRUST_VERDICT_TRUSTED) {
            const std::string reason = std::string("signed metadata rejected: ") +
                                       verdict_name(out_verdict->verdict) +
                                       (out_verdict->reason[0] != '\0'
                                            ? std::string(" (") + out_verdict->reason + ")"
                                            : std::string());
            return edgeflow::error::set(EF_UNTRUSTED, reason.c_str());
        }

        // 2. Compatibility precheck before any source/archive processing.
        if (snapshot != nullptr) {
            ef_model_compatibility_result_t compat;
            std::memset(&compat, 0, sizeof compat);
            compat.struct_size = sizeof compat;
            compat.struct_version = EF_MODEL_COMPAT_RESULT_VERSION;
            status = registry_handle->check_manifest_compatible(manifest, snapshot, &compat, &error);
            if (status != EF_OK) return return_status(status, error);
            if (compat.verdict != EF_MODEL_VERDICT_COMPATIBLE) {
                const std::string reason =
                    std::string("model is not compatible with capability snapshot: ") + compat.detail;
                return edgeflow::error::set(EF_NOT_SUPPORTED, reason.c_str());
            }
        }

        if (manifest.artifacts.size() != 1) {
            return edgeflow::error::set(
                EF_NOT_SUPPORTED,
                "multi-artifact install is not supported in this slice (rejected before extraction)");
        }
        const auto& artifact = manifest.artifacts[0];
        const ModelKey key{manifest.model_id, manifest.version, manifest.variant};

        // 3. Integrity / hardened bundle extraction.
        if ((flags & EF_MODEL_IMPORT_SOURCE_ARCHIVE_TAR) != 0) {
            std::vector<edgeflow::trust::ExpectedFile> expected;
            expected.push_back(edgeflow::trust::ExpectedFile{artifact.path, artifact.size_bytes,
                                                              artifact.sha256});
            Extraction extraction;
            status = edgeflow::trust::extract_tar_bundle(
                source_path, registry_handle->staging_root(), expected, &extraction, &error,
                edgeflow::trust::ArchiveLimits{});
            if (status != EF_OK) return return_status(status, error);
            Record record;
            status = registry_handle->import_file(manifest, nullptr, extraction.files[0], &record,
                                                  &error);
            std::error_code ec;
            std::filesystem::remove_all(extraction.staging_dir, ec);
            if (status != EF_OK) return return_status(status, error);
            registry_handle->export_record(key, record, out_record);
            return EF_OK;
        }

        ef_integrity_result_t integrity;
        std::memset(&integrity, 0, sizeof integrity);
        integrity.struct_size = sizeof integrity;
        integrity.struct_version = EF_INTEGRITY_RESULT_VERSION;
        status = edgeflow::trust::verify_file_integrity(
            source_path, artifact.size_bytes, artifact.sha256, &integrity, &error);
        if (status != EF_OK) return return_status(status, error);
        if (!integrity.verified) {
            return edgeflow::error::set(
                EF_INTEGRITY,
                "artifact exact size or SHA-256 digest does not match the signed manifest");
        }

        // 4. M1 validation/install/commit.
        Record record;
        status = registry_handle->import_file(manifest, nullptr, source_path, &record, &error);
        if (status != EF_OK) return return_status(status, error);
        registry_handle->export_record(key, record, out_record);
        return EF_OK;
    });
}
