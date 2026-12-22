#include <edgeflow/edgeflow.h>

#include "api/model_handles.h"
#include "error/error.h"
#include "error/exception_boundary.h"
#include "model/model_manifest.h"
#include "model/model_registry.h"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>

namespace {

using edgeflow::model::Lease;
using edgeflow::model::ManifestData;
using edgeflow::model::ModelKey;
using edgeflow::model::ModelRegistry;
using edgeflow::model::Record;
using edgeflow::model::Transfer;

std::mutex g_token_mutex;
std::atomic<std::uint64_t> g_next_token{0x100000000ull};
std::map<std::uintptr_t, std::shared_ptr<ModelRegistry>> g_registries;
std::map<std::uintptr_t, std::shared_ptr<Lease>> g_leases;
std::map<std::uintptr_t, std::shared_ptr<Transfer>> g_transfers;

template <typename T>
std::uintptr_t token_key(const T* handle) {
    return reinterpret_cast<std::uintptr_t>(handle);
}

template <typename T>
T* make_token() {
    return reinterpret_cast<T*>(static_cast<std::uintptr_t>(g_next_token.fetch_add(1)));
}

ef_status_t return_status(ef_status_t status, const std::string& error) {
    if (status != EF_OK) {
        edgeflow::error::set(status, error.empty() ? nullptr : error.c_str());
    }
    return status;
}

std::shared_ptr<ModelRegistry> lookup_registry(ef_model_registry_t* handle) {
    if (handle == nullptr) return nullptr;
    std::lock_guard<std::mutex> lock(g_token_mutex);
    const auto it = g_registries.find(token_key(handle));
    if (it == g_registries.end()) return nullptr;
    return it->second;
}

bool valid_record_out(const ef_model_record_t* out) {
    return out != nullptr && out->struct_size >= sizeof(ef_model_record_t) &&
           out->struct_version == EF_MODEL_RECORD_VERSION;
}

ef_status_t parse_manifest(
    const ef_model_manifest_t* manifest,
    ManifestData* out,
    std::string* error) {
    return edgeflow::model::manifest_from_public(manifest, out, error);
}

bool valid_cstr(const char* value) {
    return value != nullptr && value[0] != '\0';
}

ef_status_t validate_compat_result_out(const ef_model_compatibility_result_t* result) {
    if (result == nullptr || result->struct_size < sizeof(ef_model_compatibility_result_t)) {
        return EF_INVALID_ARGUMENT;
    }
    if (result->struct_version != EF_MODEL_COMPAT_RESULT_VERSION) return EF_NOT_SUPPORTED;
    return EF_OK;
}

}  // namespace

namespace edgeflow::api {
std::shared_ptr<edgeflow::model::ModelRegistry> acquire_model_registry(ef_model_registry_t* handle) {
    return lookup_registry(handle);
}
}  // namespace edgeflow::api

extern "C" EF_API ef_status_t ef_model_manifest_digest(
    const ef_model_manifest_t* manifest,
    char* out_digest_hex,
    size_t out_size) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        std::string error;
        if (out_digest_hex == nullptr || out_size < EF_MODEL_DIGEST_HEX + 1) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "digest output buffer is too small");
        }
        ManifestData data;
        ef_status_t status = parse_manifest(manifest, &data, &error);
        if (status != EF_OK) return return_status(status, error);
        std::memcpy(out_digest_hex, data.digest.c_str(), EF_MODEL_DIGEST_HEX + 1);
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_model_registry_create(
    const ef_model_registry_config_t* config,
    ef_model_registry_t** out_registry) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_registry == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "registry output is null");
        }
        *out_registry = nullptr;
        if (config == nullptr || config->struct_size < sizeof(ef_model_registry_config_t)) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "registry config is null or undersized");
        }
        if (config->struct_version != EF_MODEL_REGISTRY_CONFIG_VERSION) {
            return edgeflow::error::set(EF_NOT_SUPPORTED, "unsupported registry config version");
        }
        if (config->flags != 0) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "unknown critical registry config flag");
        }
        if (config->storage_root == nullptr || config->storage_root[0] == '\0') {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "storage_root is missing");
        }
        std::string error;
        std::shared_ptr<ModelRegistry> registry;
        const ef_status_t status = ModelRegistry::create(
            config->storage_root, config->cache_quota_bytes, &registry, &error);
        if (status != EF_OK) return return_status(status, error);
        std::lock_guard<std::mutex> lock(g_token_mutex);
        auto* token = make_token<ef_model_registry_t>();
        g_registries[token_key(token)] = std::move(registry);
        *out_registry = token;
        return EF_OK;
    });
}

extern "C" EF_API void ef_model_registry_destroy(ef_model_registry_t* registry) {
    (void)edgeflow::error::boundary([&]() -> ef_status_t {
        if (registry == nullptr) return EF_OK;
        std::lock_guard<std::mutex> lock(g_token_mutex);
        const auto it = g_registries.find(token_key(registry));
        if (it == g_registries.end()) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "invalid or released model registry handle");
        }
        g_registries.erase(it);
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_model_register(
    ef_model_registry_t* registry,
    const ef_model_manifest_t* manifest,
    ef_model_record_t* out_record) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        auto handle = lookup_registry(registry);
        if (!handle) return edgeflow::error::set(EF_INVALID_HANDLE, "invalid model registry handle");
        if (!valid_record_out(out_record)) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "record output is null or invalid");
        }
        std::string error;
        ManifestData data;
        ef_status_t status = parse_manifest(manifest, &data, &error);
        if (status != EF_OK) return return_status(status, error);
        Record record;
        const ModelKey key{data.model_id, data.version, data.variant};
        status = handle->register_manifest(data, &record, nullptr, &error);
        if (status != EF_OK) return return_status(status, error);
        handle->export_record(key, record, out_record);
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_model_catalog_discover(
    ef_model_registry_t* registry,
    const ef_model_manifest_t* manifest,
    const char* source_ref,
    ef_model_record_t* out_record) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        auto handle = lookup_registry(registry);
        if (!handle) return edgeflow::error::set(EF_INVALID_HANDLE, "invalid model registry handle");
        if (!valid_record_out(out_record)) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "record output is null or invalid");
        }
        if (!valid_cstr(source_ref)) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "catalogue source_ref is missing");
        }
        std::string error;
        ManifestData data;
        ef_status_t status = parse_manifest(manifest, &data, &error);
        if (status != EF_OK) return return_status(status, error);
        Record record;
        const ModelKey key{data.model_id, data.version, data.variant};
        status = handle->catalog_discover(data, source_ref, &record, &error);
        if (status != EF_OK) return return_status(status, error);
        handle->export_record(key, record, out_record);
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_model_lookup(
    ef_model_registry_t* registry,
    const char* model_id,
    int64_t version,
    const char* variant,
    ef_model_record_t* out_record) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        auto handle = lookup_registry(registry);
        if (!handle) return edgeflow::error::set(EF_INVALID_HANDLE, "invalid model registry handle");
        if (!valid_cstr(model_id) || !valid_cstr(variant) || version < 1) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "model identity or version is invalid");
        }
        if (!valid_record_out(out_record)) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "record output is null or invalid");
        }
        std::string error;
        Record record;
        ef_status_t status = handle->lookup(model_id, version, variant, &record, &error);
        if (status != EF_OK) return return_status(status, error);
        handle->export_record(ModelKey{model_id, version, variant}, record, out_record);
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_model_list(
    ef_model_registry_t* registry,
    uint32_t flags,
    size_t offset,
    ef_model_record_t* out_records,
    size_t capacity,
    size_t* out_total) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        auto handle = lookup_registry(registry);
        if (!handle) return edgeflow::error::set(EF_INVALID_HANDLE, "invalid model registry handle");
        if (out_total == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "list total output is null");
        }
        if (out_records == nullptr && capacity > 0) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "list output array is null");
        }
        if ((flags & ~EF_MODEL_LIST_INCLUDE_REMOTE_ONLY) != 0) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "unknown list flag set");
        }
        std::vector<Record> records;
        std::size_t total = 0;
        const ef_status_t status = handle->list(
            (flags & EF_MODEL_LIST_INCLUDE_REMOTE_ONLY) != 0, offset, capacity, &records, &total);
        if (status != EF_OK) return status;
        *out_total = total;
        std::size_t index = 0;
        for (const Record& record : records) {
            if (!valid_record_out(&out_records[index])) {
                return edgeflow::error::set(EF_INVALID_ARGUMENT, "record output element is invalid");
            }
            const ModelKey key{record.manifest.model_id, record.manifest.version,
                               record.manifest.variant};
            handle->export_record(key, record, &out_records[index]);
            ++index;
        }
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_model_import_file(
    ef_model_registry_t* registry,
    const ef_model_manifest_t* manifest,
    const ef_capability_snapshot_t* snapshot,
    const char* source_path,
    ef_model_record_t* out_record) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        auto handle = lookup_registry(registry);
        if (!handle) return edgeflow::error::set(EF_INVALID_HANDLE, "invalid model registry handle");
        if (!valid_record_out(out_record)) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "record output is null or invalid");
        }
        if (!valid_cstr(source_path)) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "source_path is missing");
        }
        std::string error;
        ManifestData data;
        ef_status_t status = parse_manifest(manifest, &data, &error);
        if (status != EF_OK) return return_status(status, error);
        Record record;
        status = handle->import_file(data, snapshot, source_path, &record, &error);
        if (status != EF_OK) return return_status(status, error);
        handle->export_record(ModelKey{data.model_id, data.version, data.variant}, record, out_record);
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_model_transfer_begin(
    ef_model_registry_t* registry,
    const ef_model_manifest_t* manifest,
    ef_model_transfer_t** out_transfer,
    ef_model_record_t* out_record) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        auto handle = lookup_registry(registry);
        if (!handle) return edgeflow::error::set(EF_INVALID_HANDLE, "invalid model registry handle");
        if (out_transfer == nullptr || !valid_record_out(out_record)) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "transfer output is null or invalid");
        }
        *out_transfer = nullptr;
        std::string error;
        ManifestData data;
        ef_status_t status = parse_manifest(manifest, &data, &error);
        if (status != EF_OK) return return_status(status, error);
        std::shared_ptr<Transfer> transfer;
        Record record;
        status = handle->begin_transfer(data, &transfer, &record, &error);
        if (status != EF_OK) return return_status(status, error);
        {
            std::lock_guard<std::mutex> lock(g_token_mutex);
            auto* token = make_token<ef_model_transfer_t>();
            g_transfers[token_key(token)] = transfer;
            *out_transfer = token;
        }
        handle->export_record(ModelKey{data.model_id, data.version, data.variant}, record, out_record);
        return EF_OK;
    });
}

namespace {

std::shared_ptr<Transfer> lookup_transfer(
    ef_model_registry_t* registry_handle,
    ef_model_transfer_t* transfer,
    ef_status_t* out_status) {
    if (transfer == nullptr) {
        *out_status = EF_INVALID_ARGUMENT;
        return nullptr;
    }
    auto registry = lookup_registry(registry_handle);
    if (!registry) {
        *out_status = EF_INVALID_HANDLE;
        return nullptr;
    }
    std::lock_guard<std::mutex> lock(g_token_mutex);
    const auto it = g_transfers.find(token_key(transfer));
    if (it == g_transfers.end()) {
        *out_status = EF_INVALID_HANDLE;
        return nullptr;
    }
    if (!it->second || it->second->registry.get() != registry.get()) {
        *out_status = EF_INVALID_HANDLE;
        return nullptr;
    }
    return it->second;
}

}  // namespace

extern "C" EF_API ef_status_t ef_model_transfer_progress(
    ef_model_registry_t* registry,
    ef_model_transfer_t* transfer,
    uint64_t bytes_received,
    uint64_t total_bytes) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_status_t lookup_status = EF_OK;
        auto token = lookup_transfer(registry, transfer, &lookup_status);
        if (!token) return edgeflow::error::set(lookup_status, "invalid model transfer handle");
        std::string error;
        const ef_status_t status = token->registry->transfer_progress(
            *token, bytes_received, total_bytes, &error);
        return return_status(status, error);
    });
}

extern "C" EF_API ef_status_t ef_model_transfer_status(
    ef_model_registry_t* registry,
    ef_model_transfer_t* transfer,
    ef_model_transfer_status_t* out_status) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_status == nullptr || out_status->struct_size < sizeof(ef_model_transfer_status_t)) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "transfer status output is invalid");
        }
        if (out_status->struct_version != EF_MODEL_TRANSFER_STATUS_VERSION) {
            return edgeflow::error::set(EF_NOT_SUPPORTED, "unsupported transfer status version");
        }
        ef_status_t lookup_status = EF_OK;
        auto token = lookup_transfer(registry, transfer, &lookup_status);
        if (!token) return edgeflow::error::set(lookup_status, "invalid model transfer handle");
        out_status->state = token->finished ? EF_MODEL_STATE_INSTALLED : EF_MODEL_STATE_DOWNLOADING;
        out_status->bytes_received = token->bytes_received;
        out_status->total_bytes = token->total_bytes;
        out_status->finished = token->finished ? 1u : 0u;
        out_status->flags = 0;
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_model_transfer_complete(
    ef_model_registry_t* registry,
    ef_model_transfer_t* transfer,
    const char* staged_path,
    ef_model_record_t* out_record) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_status_t lookup_status = EF_OK;
        auto token = lookup_transfer(registry, transfer, &lookup_status);
        if (!token) return edgeflow::error::set(lookup_status, "invalid model transfer handle");
        if (!valid_cstr(staged_path)) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "staged_path is missing");
        }
        if (!valid_record_out(out_record)) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "record output is null or invalid");
        }
        std::string error;
        Record record;
        const ef_status_t status = token->registry->transfer_complete(*token, staged_path, &record, &error);
        if (status != EF_OK) return return_status(status, error);
        token->registry->export_record(token->key, record, out_record);
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_model_transfer_cancel(
    ef_model_registry_t* registry,
    ef_model_transfer_t* transfer) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_status_t lookup_status = EF_OK;
        auto token = lookup_transfer(registry, transfer, &lookup_status);
        if (!token) return edgeflow::error::set(lookup_status, "invalid model transfer handle");
        std::string error;
        const ef_status_t status = token->registry->transfer_cancel(*token, &error);
        return return_status(status, error);
    });
}

extern "C" EF_API ef_status_t ef_model_transfer_fail(
    ef_model_registry_t* registry,
    ef_model_transfer_t* transfer,
    const char* reason) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_status_t lookup_status = EF_OK;
        auto token = lookup_transfer(registry, transfer, &lookup_status);
        if (!token) return edgeflow::error::set(lookup_status, "invalid model transfer handle");
        if (reason == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "transfer failure reason is null");
        }
        std::string error;
        const ef_status_t status = token->registry->transfer_fail(*token, &error);
        return return_status(status, error);
    });
}

extern "C" EF_API void ef_model_transfer_release(ef_model_transfer_t* transfer) {
    (void)edgeflow::error::boundary([&]() -> ef_status_t {
        if (transfer == nullptr) return EF_OK;
        std::lock_guard<std::mutex> lock(g_token_mutex);
        const auto it = g_transfers.find(token_key(transfer));
        if (it == g_transfers.end()) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "invalid or released model transfer handle");
        }
        std::shared_ptr<Transfer> token = it->second;
        g_transfers.erase(it);
        lock.~lock_guard();
        token.reset();
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_model_activate(
    ef_model_registry_t* registry,
    const char* model_id,
    int64_t version,
    const char* variant,
    uint64_t expected_generation,
    uint64_t* out_generation) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        auto handle = lookup_registry(registry);
        if (!handle) return edgeflow::error::set(EF_INVALID_HANDLE, "invalid model registry handle");
        if (!valid_cstr(model_id) || !valid_cstr(variant) || version < 1) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "model identity or version is invalid");
        }
        if (out_generation == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "generation output is null");
        }
        std::string error;
        const ef_status_t status = handle->activate(
            model_id, version, variant, expected_generation, out_generation, &error);
        return return_status(status, error);
    });
}

extern "C" EF_API ef_status_t ef_model_acquire_lease(
    ef_model_registry_t* registry,
    const char* model_id,
    int64_t version,
    const char* variant,
    ef_model_lease_t** out_lease,
    ef_model_record_t* out_record) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        auto handle = lookup_registry(registry);
        if (!handle) return edgeflow::error::set(EF_INVALID_HANDLE, "invalid model registry handle");
        if (out_lease == nullptr || !valid_record_out(out_record)) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "lease output is null or invalid");
        }
        *out_lease = nullptr;
        if (!valid_cstr(model_id) || !valid_cstr(variant) || version < 0) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "model identity or version is invalid");
        }
        std::string error;
        std::shared_ptr<Lease> lease;
        Record record;
        const ef_status_t status = handle->acquire_lease(
            model_id, version, variant, &lease, &record, &error);
        if (status != EF_OK) return return_status(status, error);
        {
            std::lock_guard<std::mutex> lock(g_token_mutex);
            auto* token = make_token<ef_model_lease_t>();
            g_leases[token_key(token)] = lease;
            *out_lease = token;
        }
        const int64_t resolved = record.manifest.version;
        handle->export_record(ModelKey{model_id, resolved, variant}, record, out_record);
        return EF_OK;
    });
}

extern "C" EF_API void ef_model_lease_release(ef_model_lease_t* lease) {
    (void)edgeflow::error::boundary([&]() -> ef_status_t {
        if (lease == nullptr) return EF_OK;
        std::shared_ptr<Lease> token;
        {
            std::lock_guard<std::mutex> lock(g_token_mutex);
            const auto it = g_leases.find(token_key(lease));
            if (it == g_leases.end()) {
                return edgeflow::error::set(EF_INVALID_HANDLE, "invalid or released model lease handle");
            }
            token = it->second;
            g_leases.erase(it);
        }
        token.reset();
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_model_rollback(
    ef_model_registry_t* registry,
    const char* model_id,
    int64_t target_version,
    const char* variant,
    uint64_t expected_generation,
    uint64_t* out_generation) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        auto handle = lookup_registry(registry);
        if (!handle) return edgeflow::error::set(EF_INVALID_HANDLE, "invalid model registry handle");
        if (!valid_cstr(model_id) || !valid_cstr(variant) || target_version < 1) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "rollback target is invalid");
        }
        if (out_generation == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "generation output is null");
        }
        std::string error;
        const ef_status_t status = handle->rollback(
            model_id, target_version, variant, expected_generation, out_generation, &error);
        return return_status(status, error);
    });
}

extern "C" EF_API ef_status_t ef_model_remove(
    ef_model_registry_t* registry,
    const char* model_id,
    int64_t version,
    const char* variant,
    uint32_t flags) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        auto handle = lookup_registry(registry);
        if (!handle) return edgeflow::error::set(EF_INVALID_HANDLE, "invalid model registry handle");
        if (!valid_cstr(model_id) || !valid_cstr(variant) || version < 1) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "model identity or version is invalid");
        }
        std::string error;
        const ef_status_t status = handle->remove(model_id, version, variant, flags, &error);
        return return_status(status, error);
    });
}

extern "C" EF_API ef_status_t ef_model_cache_stats(
    ef_model_registry_t* registry,
    ef_model_cache_stats_t* out_stats) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        auto handle = lookup_registry(registry);
        if (!handle) return edgeflow::error::set(EF_INVALID_HANDLE, "invalid model registry handle");
        if (out_stats == nullptr || out_stats->struct_size < sizeof(ef_model_cache_stats_t)) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "cache stats output is invalid");
        }
        if (out_stats->struct_version != EF_MODEL_CACHE_STATS_VERSION) {
            return edgeflow::error::set(EF_NOT_SUPPORTED, "unsupported cache stats version");
        }
        std::string error;
        const ef_status_t status = handle->cache_stats(out_stats, &error);
        return return_status(status, error);
    });
}

extern "C" EF_API ef_status_t ef_model_cache_set_quota(
    ef_model_registry_t* registry,
    uint64_t quota_bytes) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        auto handle = lookup_registry(registry);
        if (!handle) return edgeflow::error::set(EF_INVALID_HANDLE, "invalid model registry handle");
        std::string error;
        const ef_status_t status = handle->cache_set_quota(quota_bytes, &error);
        return return_status(status, error);
    });
}

extern "C" EF_API ef_status_t ef_model_cache_evict(
    ef_model_registry_t* registry,
    uint64_t target_max_bytes,
    uint64_t* out_freed_bytes) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        auto handle = lookup_registry(registry);
        if (!handle) return edgeflow::error::set(EF_INVALID_HANDLE, "invalid model registry handle");
        if (out_freed_bytes == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "freed output is null");
        }
        std::string error;
        const ef_status_t status = handle->cache_evict(target_max_bytes, out_freed_bytes, &error);
        return return_status(status, error);
    });
}

extern "C" EF_API ef_status_t ef_model_registry_reconcile(
    ef_model_registry_t* registry,
    ef_model_reconcile_report_t* out_report) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        auto handle = lookup_registry(registry);
        if (!handle) return edgeflow::error::set(EF_INVALID_HANDLE, "invalid model registry handle");
        if (out_report == nullptr || out_report->struct_size < sizeof(ef_model_reconcile_report_t)) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "reconcile report output is invalid");
        }
        if (out_report->struct_version != EF_MODEL_RECONCILE_REPORT_VERSION) {
            return edgeflow::error::set(EF_NOT_SUPPORTED, "unsupported reconcile report version");
        }
        std::string error;
        const ef_status_t status = handle->reconcile(out_report, &error);
        return return_status(status, error);
    });
}

extern "C" EF_API ef_status_t ef_model_check_compatible(
    ef_model_registry_t* registry,
    const char* model_id,
    int64_t version,
    const char* variant,
    const ef_capability_snapshot_t* snapshot,
    ef_model_compatibility_result_t* out_result) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        auto handle = lookup_registry(registry);
        if (!handle) return edgeflow::error::set(EF_INVALID_HANDLE, "invalid model registry handle");
        if (!valid_cstr(model_id) || !valid_cstr(variant) || version < 1) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "model identity or version is invalid");
        }
        const ef_status_t valid = validate_compat_result_out(out_result);
        if (valid == EF_INVALID_ARGUMENT) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "compatibility result output is invalid");
        }
        if (valid == EF_NOT_SUPPORTED) {
            return edgeflow::error::set(EF_NOT_SUPPORTED, "unsupported compatibility result version");
        }
        std::string error;
        const ef_status_t status = handle->check_compatible(
            model_id, version, variant, snapshot, out_result, &error);
        return return_status(status, error);
    });
}

extern "C" EF_API ef_status_t ef_model_discover_compatible(
    ef_model_registry_t* registry,
    const ef_capability_snapshot_t* snapshot,
    ef_model_compatibility_result_t* out_results,
    size_t capacity,
    size_t* out_total) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        auto handle = lookup_registry(registry);
        if (!handle) return edgeflow::error::set(EF_INVALID_HANDLE, "invalid model registry handle");
        if (out_total == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "discovery total output is null");
        }
        if (out_results == nullptr && capacity > 0) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "discovery result array is null");
        }
        for (size_t index = 0; index < capacity; ++index) {
            const ef_status_t valid = validate_compat_result_out(&out_results[index]);
            if (valid == EF_INVALID_ARGUMENT) {
                return edgeflow::error::set(EF_INVALID_ARGUMENT, "discovery result element is invalid");
            }
            if (valid == EF_NOT_SUPPORTED) {
                return edgeflow::error::set(EF_NOT_SUPPORTED, "unsupported discovery result version");
            }
        }
        std::string error;
        std::vector<ef_model_compatibility_result_t> results;
        std::size_t total = 0;
        const ef_status_t status = handle->discover_compatible(
            snapshot, capacity, &results, &total, &error);
        if (status != EF_OK) return return_status(status, error);
        *out_total = total;
        for (std::size_t index = 0; index < results.size() && index < capacity; ++index) {
            out_results[index] = results[index];
        }
        if (capacity < total) {
            return return_status(EF_RESOURCE_EXHAUSTED, "discovery output capacity is too small");
        }
        return EF_OK;
    });
}
