#pragma once

#include <edgeflow/ef_session.h>

#include "adapter/runtime_adapter.h"
#include "buffer/buffer.h"
#include "model/model_registry.h"
#include "resource/governor.h"
#include "tensor/tensor_spec.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>

namespace edgeflow::session {

enum class SessionState : int32_t {
    Unloaded = EF_SESSION_STATE_UNLOADED,
    Loading = EF_SESSION_STATE_LOADING,
    Ready = EF_SESSION_STATE_READY,
    Draining = EF_SESSION_STATE_DRAINING,
    Closed = EF_SESSION_STATE_CLOSED,
    Quarantined = EF_SESSION_STATE_QUARANTINED,
};

struct SessionKey {
    std::string model_id;
    int64_t version = 0;
    std::string variant;
    std::string manifest_digest;
    std::string artifact_sha256;
    uint64_t artifact_bytes = 0;
    std::string runtime_id;
    std::string runtime_version;
    std::string build_id;
    std::string device_platform;
    std::string execution_config;
    std::string precision;
    std::string backend;
    std::string digest;

    void fill_public(ef_session_key_t* out) const;
};

// Validates resolution + open options and computes the exact session key.
ef_status_t build_session_key(
    const ef_runtime_resolution_t& resolution,
    const ef_session_open_options_t& options,
    SessionKey* out,
    std::string* error);

class Session;
class SessionManager;

struct LeaseRecord {
    std::shared_ptr<Session> session;
    uint64_t lease_id = 0;
    std::atomic<bool> active{true};
    std::string resource_id;
};

class Session final : public std::enable_shared_from_this<Session> {
public:
    Session(std::weak_ptr<SessionManager> manager,
            std::shared_ptr<resource::ResourceGovernor> governor,
            SessionKey key,
            uint64_t load_attempt,
            uint32_t max_active_leases,
            uint64_t model_estimate,
            uint64_t runtime_estimate,
            uint64_t working_set_estimate,
            uint32_t quarantine_failure_threshold);

    // Runs on the single-flight creator thread. Performs pinned record/artifact
    // verification, resource reservation, adapter validate+load and contract
    // checks; publishes READY or records one structured failure for waiters and
    // cleans up exactly once.
    ef_status_t perform_load(
        const std::shared_ptr<model::ModelRegistry>& registry,
        const ef_runtime_resolution_t& resolution);

    ef_status_t wait_ready(std::string* error);

    ef_status_t acquire_lease(std::shared_ptr<LeaseRecord>* out_lease, std::string* error);
    ef_status_t release_lease(LeaseRecord& lease, std::string* error);
    ef_status_t execute_with_lease(
        LeaseRecord& lease,
        const TensorSpec& input_spec,
        const Buffer& input_data,
        std::shared_ptr<Buffer>* out_output,
        std::string* error);
    ef_status_t execute(
        const TensorSpec& input_spec,
        const Buffer& input_data,
        std::shared_ptr<Buffer>* out_output,
        std::string* error);

    ef_status_t request_close(std::string* error);
    ef_status_t quarantine(const char* reason, std::string* error);
    ef_status_t get_info(ef_session_info_t* out_info, std::string* error);
    ef_status_t input_spec(TensorSpec* out_spec, std::string* error) const;
    ef_status_t output_spec(TensorSpec* out_spec, std::string* error) const;

    uint64_t telemetry_id() const { return telemetry_id_; }

    SessionState state() const;
    uint32_t active_leases() const;
    uint64_t last_used_tick() const;
    const SessionKey& key() const;

private:
    void mark_load_failed(ef_status_t status, const std::string& error_message);
    void finalize_resources_if_idle();
    void release_load_resources(const std::string& model_rid, const std::string& runtime_rid);

    std::weak_ptr<SessionManager> manager_;
    std::shared_ptr<resource::ResourceGovernor> governor_;
    SessionKey key_;
    uint64_t load_attempt_;
    uint32_t max_active_leases_;
    uint64_t model_estimate_;
    uint64_t runtime_estimate_;
    uint64_t working_set_estimate_;
    uint32_t quarantine_failure_threshold_;

    mutable std::mutex mutex_;
    std::condition_variable load_cv_;
    std::mutex execution_mutex_;

    SessionState state_ = SessionState::Unloaded;
    bool load_done_ = false;
    ef_status_t load_status_ = EF_OK;
    std::string load_error_;
    bool close_requested_ = false;
    bool resources_released_ = true;
    uint32_t active_leases_ = 0;
    uint32_t consecutive_failures_ = 0;
    uint64_t next_lease_id_ = 1;
    std::set<uint64_t> active_lease_ids_;
    std::string model_resource_id_;
    std::string runtime_resource_id_;
    uint64_t last_used_tick_ = 0;
    std::string quarantine_reason_;

    std::unique_ptr<adapter::RuntimeAdapter> adapter_;
    TensorSpec input_spec_;
    TensorSpec output_spec_;
    uint64_t telemetry_id_ = 0;
    std::atomic<bool> telemetry_first_execution_{true};
};

class SessionManager final : public std::enable_shared_from_this<SessionManager> {
public:
    static ef_status_t create(
        const ef_session_manager_config_t& config,
        std::shared_ptr<model::ModelRegistry> registry,
        std::shared_ptr<SessionManager>* out_manager,
        std::string* error);

    ef_status_t open(
        const ef_runtime_resolution_t& resolution,
        const ef_session_open_options_t& options,
        std::shared_ptr<Session>* out_session,
        std::string* error);

    ef_status_t shutdown(std::string* error);
    ef_status_t apply_memory_pressure(uint32_t percent_reduction, std::string* error);
    ef_status_t stats(ef_session_manager_stats_t* out_stats, std::string* error) const;

    std::shared_ptr<resource::ResourceGovernor> governor() const { return governor_; }
    uint32_t max_active_leases_per_session() const { return max_active_leases_per_session_; }
    uint32_t quarantine_failure_threshold() const { return quarantine_failure_threshold_; }
    uint64_t model_estimate() const { return model_estimate_; }
    uint64_t runtime_estimate() const { return runtime_estimate_; }
    uint64_t working_set_estimate() const { return working_set_estimate_; }

    bool try_begin_execution();
    void end_execution();
    void remove_session(const std::string& key_digest, const Session* session);
    void note_load_failed();

private:
    friend class Session;

    SessionManager() = default;

    std::shared_ptr<model::ModelRegistry> registry_;
    std::shared_ptr<resource::ResourceGovernor> governor_;
    uint32_t max_sessions_ = 1;
    uint32_t max_active_leases_per_session_ = 1;
    uint32_t max_concurrent_executions_ = 1;
    uint32_t quarantine_failure_threshold_ = 3;
    uint64_t model_estimate_ = 1;
    uint64_t runtime_estimate_ = 0;
    uint64_t working_set_estimate_ = 1;

    mutable std::mutex mutex_;
    std::map<std::string, std::shared_ptr<Session>> pool_;
    bool shutting_down_ = false;

    uint32_t sessions_closed_ = 0;
    uint32_t active_executions_ = 0;
    uint32_t max_active_executions_observed_ = 0;
    uint32_t load_attempts_ = 0;
    uint32_t pool_hits_ = 0;
    uint32_t single_flight_joins_ = 0;
    uint32_t load_failures_ = 0;
    uint32_t pressure_events_ = 0;
};

std::atomic<uint64_t>& session_tick();

}  // namespace edgeflow::session
