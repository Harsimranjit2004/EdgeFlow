#pragma once

#include <edgeflow/ef_model.h>

#include "model/model_manifest.h"

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace edgeflow::model {

struct ModelKey {
    std::string model_id;
    std::int64_t version = 0;
    std::string variant;

    bool operator<(const ModelKey& other) const {
        if (model_id != other.model_id) return model_id < other.model_id;
        if (version != other.version) return version < other.version;
        return variant < other.variant;
    }
};

struct Record {
    ManifestData manifest;
    bool manifest_loaded = true;
    ef_model_state_t state = EF_MODEL_STATE_REGISTERED;
    std::uint64_t lru_rank = 0;
    std::string source_ref;
};

struct ActivePointer {
    std::int64_t version = 0; // 0 = no active version
    std::uint64_t generation = 0;
};

struct RegistryData {
    std::uint64_t quota_bytes = 0;
    std::uint64_t next_lru = 1;
    std::map<ModelKey, Record> records;
    std::map<std::pair<std::string, std::string>, ActivePointer> active;
};

class ModelRegistry;

struct Transfer {
    std::shared_ptr<ModelRegistry> registry;
    std::uint64_t id = 0;
    ModelKey key;
    std::string manifest_digest;
    std::string artifact_sha256;
    std::uint64_t expected_size = 0;
    std::uint64_t bytes_received = 0;
    std::uint64_t total_bytes = 0;
    bool finished = false;

    ~Transfer();
};

class ModelRegistry : public std::enable_shared_from_this<ModelRegistry> {
public:
    static ef_status_t create(
        const std::string& root,
        std::uint64_t quota_bytes,
        std::shared_ptr<ModelRegistry>* out,
        std::string* error);

    ef_status_t register_manifest(
        const ManifestData& manifest,
        Record* out_record,
        bool* created,
        std::string* error);

    ef_status_t catalog_discover(
        const ManifestData& manifest,
        const std::string& source_ref,
        Record* out_record,
        std::string* error);

    ef_status_t lookup(
        const std::string& model_id,
        std::int64_t version,
        const std::string& variant,
        Record* out_record,
        std::string* error) const;

    ef_status_t list(
        bool include_remote_only,
        std::size_t offset,
        std::size_t capacity,
        std::vector<Record>* out_records,
        std::size_t* out_total) const;

    ef_status_t import_file(
        const ManifestData& manifest,
        const ef_capability_snapshot_t* snapshot,
        const std::string& source_path,
        Record* out_record,
        std::string* error);

    ef_status_t begin_transfer(
        const ManifestData& manifest,
        std::shared_ptr<Transfer>* out_transfer,
        Record* out_record,
        std::string* error);

    ef_status_t transfer_progress(
        Transfer& transfer,
        std::uint64_t bytes_received,
        std::uint64_t total_bytes,
        std::string* error);

    ef_status_t transfer_complete(
        Transfer& transfer,
        const std::string& staged_path,
        Record* out_record,
        std::string* error);

    ef_status_t transfer_cancel(Transfer& transfer, std::string* error);

    ef_status_t transfer_fail(Transfer& transfer, std::string* error);

    void abandon_transfer(const Transfer& transfer);

    ef_status_t activate(
        const std::string& model_id,
        std::int64_t version,
        const std::string& variant,
        std::uint64_t expected_generation,
        std::uint64_t* out_generation,
        std::string* error);

    ef_status_t acquire_lease(
        const std::string& model_id,
        std::int64_t version,
        const std::string& variant,
        std::shared_ptr<class Lease>* out_lease,
        Record* out_record,
        std::string* error);

    void release_lease(const ModelKey& key);

    ef_status_t rollback(
        const std::string& model_id,
        std::int64_t target_version,
        const std::string& variant,
        std::uint64_t expected_generation,
        std::uint64_t* out_generation,
        std::string* error);

    ef_status_t remove(
        const std::string& model_id,
        std::int64_t version,
        const std::string& variant,
        std::uint32_t flags,
        std::string* error);

    ef_status_t cache_stats(ef_model_cache_stats_t* out, std::string* error) const;

    ef_status_t cache_set_quota(std::uint64_t quota_bytes, std::string* error);

    ef_status_t cache_evict(
        std::uint64_t target_max_bytes,
        std::uint64_t* out_freed_bytes,
        std::string* error);

    ef_status_t reconcile(
        ef_model_reconcile_report_t* out_report,
        std::string* error);

    ef_status_t check_compatible(
        const std::string& model_id,
        std::int64_t version,
        const std::string& variant,
        const ef_capability_snapshot_t* snapshot,
        ef_model_compatibility_result_t* out_result,
        std::string* error);

    ef_status_t discover_compatible(
        const ef_capability_snapshot_t* snapshot,
        std::size_t capacity,
        std::vector<ef_model_compatibility_result_t>* out_results,
        std::size_t* out_total,
        std::string* error);

    void fill_record(const ModelKey& key, const Record& record, ef_model_record_t* out) const;
    void export_record(const ModelKey& key, const Record& record, ef_model_record_t* out) const;
    std::string staging_root() const;
    ef_status_t artifact_path(
        const std::string& model_id,
        std::int64_t version,
        const std::string& variant,
        std::string* out_path,
        std::string* out_sha256,
        std::uint64_t* out_size,
        std::string* error) const;
    ef_status_t check_manifest_compatible(
        const ManifestData& manifest,
        const ef_capability_snapshot_t* snapshot,
        ef_model_compatibility_result_t* out_result,
        std::string* error) const;

private:
    ModelRegistry() = default;

    std::string manifest_path(const std::string& digest) const;
    std::string blob_path(const std::string& sha) const;
    std::string registry_meta_path() const;
    std::string quarantine_path(const std::string& name) const;

    ef_status_t ensure_manifest_meta(const ManifestData& manifest, std::string* error) const;
    ef_status_t persist_locked(const RegistryData& data, std::string* error) const;
    ef_status_t load_locked(std::string* error);
    ef_status_t reconcile_locked(RegistryData& data, ef_model_reconcile_report_t* report,
                                 std::string* error);
    ef_status_t register_locked(
        const ManifestData& manifest,
        Record* out_record,
        bool* created,
        std::string* error);
    ef_status_t install_locked(
        const ModelKey& key,
        const ManifestData& manifest,
        const ef_capability_snapshot_t* snapshot,
        const std::string& source_path,
        bool from_transfer,
        Record* out_record,
        std::string* error);
    ef_status_t set_state_locked(const ModelKey& key, ef_model_state_t state, std::string* error);
    ef_status_t verify_blob_locked(const Record& record, bool* intact) const;
    std::set<std::string> referenced_blobs(const RegistryData& data, bool installed_only) const;
    std::uint64_t unique_installed_bytes(const RegistryData& data) const;
    bool record_pinned_locked(const ModelKey& key) const;

    mutable std::mutex mutex_;
    std::string root_;
    RegistryData data_;
    std::map<ModelKey, std::uint32_t> pins_;
    std::map<ModelKey, std::uint64_t> active_transfers_;
    std::uint64_t next_transfer_id_ = 1;
    ef_model_reconcile_report_t initial_report_ = {};
    bool corrupt_metadata_flag_ = false;
};

struct Lease {
    std::shared_ptr<ModelRegistry> registry;
    ModelKey key;
    ~Lease();
};

}  // namespace edgeflow::model
