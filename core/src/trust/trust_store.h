#pragma once

#include <edgeflow/ef_trust.h>

#include "model/model_manifest.h"
#include "trust/trust_verify.h"

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace edgeflow::trust {

using edgeflow::model::ManifestData;

struct TrustKey {
    std::string publisher_id;
    std::string key_id;
    std::array<std::uint8_t, EF_TRUST_PUBLIC_KEY_SIZE> public_key{};
    std::int32_t state = EF_TRUST_KEY_ACTIVE;
};

struct TrustStateEntry {
    std::uint64_t metadata_version = 0;
    std::uint64_t rollback_epoch = 0;
    std::int64_t last_observed_time = 0;
    std::string metadata_digest;
};

class TrustStore : public std::enable_shared_from_this<TrustStore> {
public:
    static ef_status_t create(
        const ef_trust_store_config_t* config,
        std::shared_ptr<TrustStore>* out_store,
        std::string* error);

    static ef_status_t validate_keys(
        const ef_trust_key_t* keys,
        std::uint32_t key_count,
        std::uint32_t min_signatures,
        std::vector<TrustKey>* out_keys,
        std::string* error);

    ef_status_t verify(
        const ef_signed_manifest_t* signed_manifest,
        std::int64_t now_unix,
        ef_trust_verdict_report_t* out_verdict,
        ManifestData* out_manifest,
        std::string* error);

    ef_status_t update_roots(
        const ef_trust_key_t* keys,
        std::uint32_t key_count,
        std::uint32_t min_signatures,
        std::string* error);

    ef_status_t reset_state(
        std::uint32_t flags,
        std::uint64_t* out_prev_metadata_version,
        std::uint64_t* out_prev_rollback_epoch,
        std::string* error);

    ef_status_t get_state(
        const std::string& publisher_id,
        ef_trust_state_t* out_state,
        std::string* error) const;

private:
    TrustStore() = default;

    std::string state_path() const;
    ef_status_t load_locked(std::string* error);
    ef_status_t persist_locked(const std::map<std::string, TrustStateEntry>& states,
                               std::string* error) const;

    mutable std::mutex mutex_;
    std::string root_;
    std::vector<TrustKey> keys_;
    std::uint32_t min_signatures_ = 1;
    std::int64_t max_clock_skew_seconds_ = 0;
    std::map<std::string, TrustStateEntry> states_;
    bool corrupt_ = false;
};

}  // namespace edgeflow::trust
