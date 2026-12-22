#include "session/session_manager.h"

#include "adapter/runtime_provider.h"
#include "model/model_manifest.h"
#include "model/sha256.h"
#include "resource/budget.h"
#include "runtime/runtime_capabilities.h"
#include "tensor/tensor_validation.h"
#include "telemetry/telemetry_internal.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <sstream>
#include <utility>
#include <vector>

namespace edgeflow::session {
namespace {

std::atomic<uint64_t> g_tick{1};

ef_status_t fail(std::string* error, ef_status_t status, const char* message) {
    if (error != nullptr) *error = message;
    return status;
}

bool valid_text_token(const char* value, std::size_t max_len) {
    if (value == nullptr) return false;
    const std::size_t length = std::strlen(value);
    if (length == 0 || length > max_len) return false;
    for (std::size_t i = 0; i < length; ++i) {
        const unsigned char c = static_cast<unsigned char>(value[i]);
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-' ||
                        c == '+' || c == ':';
        if (!ok) return false;
    }
    return true;
}

void copy_cstr(char* destination, std::size_t capacity, const std::string& source) {
    if (capacity == 0) return;
    const std::size_t length = source.size() < capacity - 1 ? source.size() : capacity - 1;
    std::memcpy(destination, source.data(), length);
    destination[length] = '\0';
}

bool contract_matches(const TensorSpec& spec, const model::TensorContractData& contract) {
    if (spec.dtype != contract.dtype || spec.rank != contract.rank) return false;
    if (spec.rank > EF_MAX_TENSOR_RANK) return false;
    for (uint32_t i = 0; i < contract.rank; ++i) {
        if (contract.dimensions[i] == 0 ||
            spec.shape[i] != static_cast<int64_t>(contract.dimensions[i])) {
            return false;
        }
    }
    return true;
}

uint64_t session_now_ns() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

void emit_session_event(
    ef_telemetry_event_code_t code,
    const telemetry::CorrelationContext& ctx,
    uint64_t session_id,
    const SessionKey& key,
    ef_status_t status,
    uint64_t service_ns,
    uint64_t queue_wait_ns,
    uint64_t load_ns,
    ef_telemetry_reason_code_t reason,
    uint32_t flags,
    const TensorSpec* output_spec,
    uint64_t resource_bytes) {
    if (!telemetry::enabled()) return;
    auto event = telemetry::make_base_event(code, ctx);
    event.span_id = telemetry::next_span_id();
    event.parent_span_id = ctx.parent_span_id;
    event.session_id = session_id;
    telemetry::copy_token(event.model_digest, sizeof event.model_digest, key.manifest_digest);
    telemetry::copy_token(event.runtime_id, sizeof event.runtime_id, key.runtime_id);
    telemetry::copy_token(event.runtime_build, sizeof event.runtime_build, key.build_id);
    event.status = status;
    event.reason_code = reason;
    event.flags = flags;
    event.service_ns = service_ns;
    event.queue_wait_ns = queue_wait_ns;
    event.load_ns = load_ns;
    event.duration_ns = service_ns != 0 ? service_ns : load_ns;
    event.backend_observed = EF_TELEMETRY_BACKEND_UNKNOWN;
    event.resource_estimate_bytes = resource_bytes;
    if (resource_bytes > 0) event.resource_provenance = EF_TELEMETRY_PROVENANCE_ESTIMATED;
    if (output_spec != nullptr) {
        event.output_dtype = output_spec->dtype;
        event.output_rank = output_spec->rank;
        for (uint32_t i = 0; i < output_spec->rank && i < EF_MAX_TENSOR_RANK; ++i) {
            const int64_t dim = output_spec->shape[i];
            if (dim > 0) event.output_dims[i] = static_cast<uint64_t>(dim);
        }
    }
    telemetry::record_event(event);
}

}  // namespace

std::atomic<uint64_t>& session_tick() { return g_tick; }

void SessionKey::fill_public(ef_session_key_t* out) const {
    if (out == nullptr) return;
    std::memset(out, 0, sizeof(*out));
    out->struct_size = sizeof(*out);
    out->struct_version = EF_SESSION_KEY_VERSION;
    copy_cstr(out->model_id, sizeof out->model_id, model_id);
    out->version = version;
    copy_cstr(out->variant, sizeof out->variant, variant);
    copy_cstr(out->manifest_digest, sizeof out->manifest_digest, manifest_digest);
    copy_cstr(out->artifact_sha256, sizeof out->artifact_sha256, artifact_sha256);
    out->artifact_bytes = artifact_bytes;
    copy_cstr(out->runtime_id, sizeof out->runtime_id, runtime_id);
    copy_cstr(out->runtime_version, sizeof out->runtime_version, runtime_version);
    copy_cstr(out->build_id, sizeof out->build_id, build_id);
    copy_cstr(out->device_platform, sizeof out->device_platform, device_platform);
    copy_cstr(out->execution_config, sizeof out->execution_config, execution_config);
    copy_cstr(out->precision, sizeof out->precision, precision);
    copy_cstr(out->backend, sizeof out->backend, backend);
    copy_cstr(out->key_digest, sizeof out->key_digest, digest);
}

ef_status_t build_session_key(
    const ef_runtime_resolution_t& resolution,
    const ef_session_open_options_t& options,
    SessionKey* out,
    std::string* error) {
    if (out == nullptr) return fail(error, EF_INVALID_ARGUMENT, "session key output is null");
    if (resolution.struct_size < sizeof(ef_runtime_resolution_t) ||
        resolution.struct_version != EF_RUNTIME_RESOLUTION_VERSION || resolution.flags != 0 ||
        resolution.verdict != EF_MODEL_VERDICT_COMPATIBLE || resolution.reasons != 0) {
        return fail(error, EF_INVALID_ARGUMENT, "a compatible zero-reason resolution is required");
    }
    if (resolution.model_id[0] == '\0' || resolution.variant[0] == '\0' ||
        resolution.version < 1 ||
        !model::is_sha256_hex(resolution.manifest_digest) ||
        !model::is_sha256_hex(resolution.artifact_sha256) ||
        resolution.artifact_bytes == 0 || resolution.runtime_id[0] == '\0' ||
        resolution.runtime_version[0] == '\0' || resolution.build_id[0] == '\0' ||
        !model::is_sha256_hex(resolution.snapshot_key)) {
        return fail(error, EF_INVALID_ARGUMENT, "pinned resolution is incomplete");
    }
    if (options.struct_size < sizeof(ef_session_open_options_t) ||
        options.struct_version != EF_SESSION_OPEN_OPTIONS_VERSION || options.flags != 0) {
        return fail(error, EF_INVALID_ARGUMENT, "session open options are invalid");
    }
    if (!valid_text_token(options.device_platform, EF_SESSION_PLATFORM_MAX)) {
        return fail(error, EF_INVALID_ARGUMENT, "device_platform option is invalid");
    }
    if (!valid_text_token(options.execution_config, EF_SESSION_CONFIG_MAX)) {
        return fail(error, EF_INVALID_ARGUMENT, "execution_config option is invalid");
    }
    if (!valid_text_token(options.precision, EF_MODEL_TOKEN_MAX)) {
        return fail(error, EF_INVALID_ARGUMENT, "precision option is invalid");
    }
    if (!valid_text_token(options.backend, EF_MODEL_TOKEN_MAX)) {
        return fail(error, EF_INVALID_ARGUMENT, "backend option is invalid");
    }

    SessionKey key;
    key.model_id = resolution.model_id;
    key.version = resolution.version;
    key.variant = resolution.variant;
    key.manifest_digest = resolution.manifest_digest;
    key.artifact_sha256 = resolution.artifact_sha256;
    key.artifact_bytes = resolution.artifact_bytes;
    key.runtime_id = resolution.runtime_id;
    key.runtime_version = resolution.runtime_version;
    key.build_id = resolution.build_id;
    key.device_platform = options.device_platform;
    key.execution_config = options.execution_config;
    key.precision = options.precision;
    key.backend = options.backend;
    std::ostringstream canonical;
    canonical << "edgeflow.session.key.v1\n";
    canonical << "model_id=" << key.model_id << "\n";
    canonical << "version=" << key.version << "\n";
    canonical << "variant=" << key.variant << "\n";
    canonical << "manifest_digest=" << key.manifest_digest << "\n";
    canonical << "artifact_sha256=" << key.artifact_sha256 << "\n";
    canonical << "artifact_bytes=" << key.artifact_bytes << "\n";
    canonical << "runtime_id=" << key.runtime_id << "\n";
    canonical << "runtime_version=" << key.runtime_version << "\n";
    canonical << "build_id=" << key.build_id << "\n";
    canonical << "device_platform=" << key.device_platform << "\n";
    canonical << "execution_config=" << key.execution_config << "\n";
    canonical << "precision=" << key.precision << "\n";
    canonical << "backend=" << key.backend << "\n";
    const std::string bytes = canonical.str();
    model::Sha256 hasher;
    hasher.update(bytes.data(), bytes.size());
    key.digest = hasher.hex_digest();
    *out = key;
    return EF_OK;
}

// ---------------------------------------------------------------------------
// Session
// ---------------------------------------------------------------------------

Session::Session(
    std::weak_ptr<SessionManager> manager,
    std::shared_ptr<resource::ResourceGovernor> governor,
    SessionKey key,
    uint64_t load_attempt,
    uint32_t max_active_leases,
    uint64_t model_estimate,
    uint64_t runtime_estimate,
    uint64_t working_set_estimate,
    uint32_t quarantine_failure_threshold)
    : manager_(std::move(manager)),
      governor_(std::move(governor)),
      key_(std::move(key)),
      load_attempt_(load_attempt),
      max_active_leases_(max_active_leases),
      model_estimate_(model_estimate),
      runtime_estimate_(runtime_estimate),
      working_set_estimate_(working_set_estimate),
      quarantine_failure_threshold_(quarantine_failure_threshold) {
    state_ = SessionState::Loading;
    telemetry_id_ = telemetry::next_object_id();
}

void Session::mark_load_failed(ef_status_t status, const std::string& error_message) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        state_ = SessionState::Closed;
        load_done_ = true;
        load_status_ = status;
        load_error_ = error_message;
        resources_released_ = true;
        model_resource_id_.clear();
        runtime_resource_id_.clear();
        active_leases_ = 0;
        active_lease_ids_.clear();
    }
    load_cv_.notify_all();
    auto manager = manager_.lock();
    if (manager) {
        manager->note_load_failed();
        manager->remove_session(key_.digest, this);
    }
}

ef_status_t Session::perform_load(
    const std::shared_ptr<model::ModelRegistry>& registry,
    const ef_runtime_resolution_t& resolution) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (state_ != SessionState::Loading) {
            return fail(nullptr, EF_INVALID_STATE, "session is not loading");
        }
        if (close_requested_) {
            // fall through to failure below
        }
    }
    bool cancelled = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        cancelled = close_requested_;
    }
    if (cancelled) {
        mark_load_failed(EF_INVALID_STATE, "session closed before load started");
        return EF_INVALID_STATE;
    }

    model::Record record;
    std::string error;
    ef_status_t status = registry->lookup(
        resolution.model_id, resolution.version, resolution.variant, &record, &error);
    if (status != EF_OK) {
        mark_load_failed(status, error);
        return status;
    }
    if (record.state != EF_MODEL_STATE_INSTALLED || !record.manifest_loaded ||
        record.manifest.digest != resolution.manifest_digest) {
        mark_load_failed(EF_STALE, "pinned model record state or digest changed");
        return EF_STALE;
    }
    std::string artifact_path;
    std::string artifact_sha;
    uint64_t artifact_size = 0;
    status = registry->artifact_path(
        resolution.model_id, resolution.version, resolution.variant,
        &artifact_path, &artifact_sha, &artifact_size, &error);
    if (status != EF_OK) {
        mark_load_failed(EF_STALE, "pinned artifact blob is unavailable or changed");
        return EF_STALE;
    }
    if (artifact_sha != resolution.artifact_sha256 || artifact_size != resolution.artifact_bytes) {
        mark_load_failed(EF_STALE, "pinned artifact identity changed");
        return EF_STALE;
    }

    std::unique_ptr<adapter::RuntimeAdapter> local_adapter =
        adapter::create_registered_runtime_adapter();
    if (!local_adapter) {
        mark_load_failed(EF_NOT_SUPPORTED, "no runtime adapter provider is registered");
        return EF_NOT_SUPPORTED;
    }
    auto cleanup_adapter = [&local_adapter]() {
        if (local_adapter) {
            std::string ignored;
            local_adapter->close(&ignored);
        }
    };
    const adapter::AdapterIdentity identity = local_adapter->identity();
    if (identity.runtime_id != resolution.runtime_id ||
        identity.runtime_version != resolution.runtime_version ||
        identity.build_id != resolution.build_id) {
        cleanup_adapter();
        mark_load_failed(EF_STALE, "runtime identity changed after resolution");
        return EF_STALE;
    }
    ef_runtime_capabilities_t current_caps;
    std::memset(&current_caps, 0, sizeof current_caps);
    current_caps.struct_size = sizeof current_caps;
    current_caps.struct_version = EF_RUNTIME_CAPABILITIES_VERSION;
    if (adapter::probe_registered_runtime_capabilities(&current_caps)) {
        status = runtime::finalize_capabilities(&current_caps, &error);
        if (status != EF_OK) {
            cleanup_adapter();
            mark_load_failed(status, error);
            return status;
        }
        if (std::strcmp(current_caps.snapshot_key, resolution.snapshot_key) != 0) {
            cleanup_adapter();
            mark_load_failed(EF_STALE, "runtime capabilities changed after resolution");
            return EF_STALE;
        }
    }

    // Reserve accounted resources before any native validate/load work.
    std::string model_rid;
    std::string runtime_rid;
    auto reserve_entry = [&](resource::ResourceCategory category, uint64_t bytes,
                             const std::string& suffix, std::string* out_rid) -> ef_status_t {
        if (bytes == 0) return EF_OK;
        resource::ReservationRequest request;
        request.owner = "session:" + key_.digest.substr(0, 12) + ":" + suffix;
        request.category = category;
        request.amount.kind = resource::AmountKind::Estimated;
        request.amount.bytes = bytes;
        resource::ReservationResult reserved = governor_->reserve(request);
        if (!reserved.ok) {
            error = "resource budget: " + reserved.error;
            return EF_QUOTA;
        }
        const std::string commit = governor_->commit_reservation(reserved.token_id, request.amount);
        if (!commit.empty()) {
            governor_->release_reservation(reserved.token_id);
            error = "resource reservation commit failed: " + commit;
            return EF_INTERNAL_ERROR;
        }
        *out_rid = resource::reservation_resource_id(reserved.token_id);
        return EF_OK;
    };
    status = reserve_entry(resource::ResourceCategory::SharedWeights, model_estimate_,
                           "model-residency", &model_rid);
    if (status != EF_OK) {
        cleanup_adapter();
        mark_load_failed(status, error);
        return status;
    }
    status = reserve_entry(resource::ResourceCategory::RuntimeOverhead, runtime_estimate_,
                           "runtime-overhead", &runtime_rid);
    if (status != EF_OK) {
        governor_->release_resource(model_rid);
        cleanup_adapter();
        mark_load_failed(status, error);
        return status;
    }
    auto release_reservations = [&]() {
        if (!model_rid.empty()) governor_->release_resource(model_rid);
        if (!runtime_rid.empty()) governor_->release_resource(runtime_rid);
        model_rid.clear();
        runtime_rid.clear();
    };

    auto abort_load = [&](ef_status_t abort_status, const std::string& abort_error) -> ef_status_t {
        cleanup_adapter();
        release_reservations();
        mark_load_failed(abort_status, abort_error);
        return abort_status;
    };

    {
        std::lock_guard<std::mutex> lock(mutex_);
        cancelled = close_requested_;
    }
    if (cancelled) return abort_load(EF_INVALID_STATE, "session closed during load");

    adapter::PinnedModelArtifact pinned;
    pinned.model_id = record.manifest.model_id;
    pinned.version = record.manifest.version;
    pinned.variant = record.manifest.variant;
    pinned.manifest_digest = record.manifest.digest;
    pinned.artifact_path = artifact_path;
    pinned.artifact_sha256 = artifact_sha;
    pinned.artifact_size = artifact_size;
    pinned.format = record.manifest.format;

    status = local_adapter->validate(pinned, &error);
    if (status != EF_OK) return abort_load(status, error);
    status = local_adapter->load(pinned, &error);
    if (status != EF_OK) return abort_load(status, error);

    {
        std::lock_guard<std::mutex> lock(mutex_);
        cancelled = close_requested_;
    }
    if (cancelled) return abort_load(EF_INVALID_STATE, "session closed during load");

    if (!contract_matches(local_adapter->input_spec(), record.manifest.input) ||
        !contract_matches(local_adapter->output_spec(), record.manifest.output)) {
        return abort_load(EF_NOT_SUPPORTED,
                          "runtime tensor contract disagrees with the pinned manifest contract");
    }

    const TensorSpec loaded_input = local_adapter->input_spec();
    const TensorSpec loaded_output = local_adapter->output_spec();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (close_requested_) {
            cancelled = true;
        } else {
            adapter_ = std::move(local_adapter);
            input_spec_ = loaded_input;
            output_spec_ = loaded_output;
            model_resource_id_ = model_rid;
            runtime_resource_id_ = runtime_rid;
            resources_released_ = false;
            state_ = SessionState::Ready;
            load_done_ = true;
            load_status_ = EF_OK;
            load_error_.clear();
            load_cv_.notify_all();
            return EF_OK;
        }
    }
    if (cancelled) return abort_load(EF_INVALID_STATE, "session closed while publishing");
    return EF_INTERNAL_ERROR;
}

ef_status_t Session::wait_ready(std::string* error) {
    std::unique_lock<std::mutex> lock(mutex_);
    load_cv_.wait(lock, [&]() { return load_done_; });
    const ef_status_t status = load_status_;
    const std::string message = load_error_;
    const bool ready = state_ == SessionState::Ready;
    lock.unlock();
    if (status != EF_OK) {
        if (error != nullptr) *error = message;
        return status;
    }
    if (!ready) {
        if (error != nullptr) *error = "session is not ready";
        return EF_INVALID_STATE;
    }
    return EF_OK;
}

SessionState Session::state() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_;
}

uint32_t Session::active_leases() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return active_leases_;
}

uint64_t Session::last_used_tick() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return last_used_tick_;
}

const SessionKey& Session::key() const { return key_; }

ef_status_t Session::acquire_lease(std::shared_ptr<LeaseRecord>* out_lease, std::string* error) {
    if (out_lease == nullptr) return fail(error, EF_INVALID_ARGUMENT, "lease output is null");
    *out_lease = nullptr;
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_ == SessionState::Draining) {
        return fail(error, EF_BUSY, "session is draining and accepts no new leases");
    }
    if (state_ != SessionState::Ready) {
        return fail(error, EF_INVALID_STATE, "session is not ready");
    }
    if (active_leases_ >= max_active_leases_) {
        return fail(error, EF_BUSY, "session active lease limit reached");
    }
    const uint64_t next_id = next_lease_id_;
    resource::ReservationRequest request;
    request.owner = "session:" + key_.digest.substr(0, 12) + ":lease:" + std::to_string(next_id);
    request.category = resource::ResourceCategory::WorkingSetReservation;
    request.amount.kind = resource::AmountKind::Estimated;
    request.amount.bytes = working_set_estimate_;
    resource::ReservationResult reserved = governor_->reserve(request);
    if (!reserved.ok) {
        if (error != nullptr) *error = "resource budget: " + reserved.error;
        return EF_QUOTA;
    }
    const std::string commit = governor_->commit_reservation(reserved.token_id, request.amount);
    if (!commit.empty()) {
        governor_->release_reservation(reserved.token_id);
        if (error != nullptr) *error = "lease reservation commit failed: " + commit;
        return EF_QUOTA;
    }
    const std::string rid = resource::reservation_resource_id(reserved.token_id);
    governor_->set_pinned(rid, true);
    next_lease_id_++;
    active_leases_++;
    active_lease_ids_.insert(next_id);
    last_used_tick_ = ++g_tick;
    auto record = std::make_shared<LeaseRecord>();
    record->session = shared_from_this();
    record->lease_id = next_id;
    record->resource_id = rid;
    record->active.store(true);
    *out_lease = std::move(record);
    return EF_OK;
}

ef_status_t Session::release_lease(LeaseRecord& lease, std::string* error) {
    if (lease.session.get() != this) {
        return fail(error, EF_INVALID_HANDLE, "lease does not belong to this session");
    }
    if (!lease.active.exchange(false)) {
        return fail(error, EF_INVALID_HANDLE, "lease was already released");
    }
    bool finalize = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = active_lease_ids_.find(lease.lease_id);
        if (found == active_lease_ids_.end()) {
            return fail(error, EF_INVALID_HANDLE, "lease is no longer active");
        }
        active_lease_ids_.erase(found);
        if (active_leases_ > 0) active_leases_--;
        if (state_ == SessionState::Draining || state_ == SessionState::Quarantined) {
            finalize = true;
        }
    }
    if (!lease.resource_id.empty()) {
        governor_->release_resource(lease.resource_id);
    }
    if (finalize) finalize_resources_if_idle();
    if (error != nullptr) error->clear();
    return EF_OK;
}

ef_status_t Session::execute_with_lease(
    LeaseRecord& lease,
    const TensorSpec& input_spec,
    const Buffer& input_data,
    std::shared_ptr<Buffer>* out_output,
    std::string* error) {
    if (out_output == nullptr) return fail(error, EF_INVALID_ARGUMENT, "output pointer is null");
    out_output->reset();
    if (!lease.active.load() || lease.session.get() != this) {
        return fail(error, EF_INVALID_HANDLE, "lease is not active");
    }
    auto manager = manager_.lock();
    if (!manager) {
        return fail(error, EF_INVALID_STATE, "session manager is unavailable");
    }
    if (!manager->try_begin_execution()) {
        return fail(error, EF_BUSY, "global execution concurrency limit reached");
    }
    struct ExecutionSlotGuard {
        SessionManager* manager;
        ~ExecutionSlotGuard() { manager->end_execution(); }
    } slot_guard{manager.get()};

    std::unique_lock<std::mutex> exec_lock(execution_mutex_);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!lease.active.load() || lease.session.get() != this) {
            return fail(error, EF_INVALID_HANDLE, "lease is not active");
        }
        if (state_ != SessionState::Ready && state_ != SessionState::Draining) {
            return fail(error, EF_INVALID_STATE,
                        state_ == SessionState::Quarantined ? "session is quarantined"
                                                            : "session is not ready");
        }
        if (!adapter_) {
            return fail(error, EF_INVALID_STATE, "session runtime resources are released");
        }
        if (!tensor_specs_match(input_spec_, input_spec)) {
            return fail(error, EF_INVALID_ARGUMENT,
                        "input tensor does not match the session input contract");
        }
    }

    std::shared_ptr<Buffer> result;
    std::string adapter_error;
    const ef_status_t status = adapter_->execute(input_data, &result, &adapter_error);
    if (status != EF_OK || !result) {
        const ef_status_t failure = status != EF_OK ? status : EF_RUNTIME_ERROR;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            consecutive_failures_++;
            if (consecutive_failures_ >= quarantine_failure_threshold_ &&
                state_ == SessionState::Ready) {
                state_ = SessionState::Quarantined;
                if (quarantine_reason_.empty()) {
                    quarantine_reason_ = "runtime execution failures reached threshold";
                }
            }
        }
        if (error != nullptr) {
            *error = adapter_error.empty() ? "runtime execution failed" : adapter_error;
        }
        return failure;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        consecutive_failures_ = 0;
    }
    *out_output = std::move(result);
    if (error != nullptr) error->clear();
    return EF_OK;
}

ef_status_t Session::execute(
    const TensorSpec& input_spec,
    const Buffer& input_data,
    std::shared_ptr<Buffer>* out_output,
    std::string* error) {
    const telemetry::CorrelationContext ctx = telemetry::current_context();
    const uint64_t telemetry_start = telemetry::enabled() ? session_now_ns() : 0;
    std::shared_ptr<LeaseRecord> lease;
    std::string lease_error;
    const ef_status_t acquired = acquire_lease(&lease, &lease_error);
    if (acquired != EF_OK) {
        if (error != nullptr) *error = lease_error;
        if (telemetry::enabled()) {
            emit_session_event(EF_TELEMETRY_EVENT_SESSION_EXECUTED, ctx, telemetry_id_, key_,
                               acquired, session_now_ns() - telemetry_start, 0, 0,
                               EF_TELEMETRY_REASON_RESOURCE_UNAVAILABLE, 0, nullptr, 0);
        }
        return acquired;
    }
    const ef_status_t status = execute_with_lease(*lease, input_spec, input_data, out_output, error);
    std::string ignored;
    (void)release_lease(*lease, &ignored);
    if (telemetry::enabled()) {
        const uint64_t duration = session_now_ns() - telemetry_start;
        const bool cold = telemetry_first_execution_.exchange(false);
        TensorSpec output_metadata;
        const TensorSpec* metadata_ptr = nullptr;
        if (status == EF_OK) {
            std::string spec_error;
            if (output_spec(&output_metadata, &spec_error) == EF_OK) metadata_ptr = &output_metadata;
        }
        ef_telemetry_reason_code_t reason = EF_TELEMETRY_REASON_NONE;
        if (status == EF_BUSY) reason = EF_TELEMETRY_REASON_QUEUE_FULL;
        else if (status == EF_QUOTA) reason = EF_TELEMETRY_REASON_BUDGET_EXHAUSTED;
        else if (status != EF_OK) reason = EF_TELEMETRY_REASON_INTERNAL_ERROR;
        emit_session_event(EF_TELEMETRY_EVENT_SESSION_EXECUTED, ctx, telemetry_id_, key_, status,
                           duration, 0, 0, reason,
                           cold ? EF_TELEMETRY_EVENT_FLAG_COLD : 0u, metadata_ptr,
                           working_set_estimate_);
        if (status != EF_OK && state() == SessionState::Quarantined) {
            emit_session_event(EF_TELEMETRY_EVENT_SESSION_QUARANTINED, ctx, telemetry_id_, key_,
                               status, 0, 0, 0, EF_TELEMETRY_REASON_SESSION_QUARANTINED, 0,
                               nullptr, 0);
        }
    }
    return status;
}

ef_status_t Session::request_close(std::string* error) {
    bool finalize = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (state_ == SessionState::Closed) {
            if (error != nullptr) error->clear();
            return EF_OK;
        }
        if (state_ == SessionState::Unloaded) {
            state_ = SessionState::Closed;
            load_done_ = true;
            load_status_ = EF_INVALID_STATE;
            load_error_ = "session closed before load";
            load_cv_.notify_all();
            return EF_OK;
        }
        if (state_ == SessionState::Loading) {
            close_requested_ = true;
            return EF_OK;
        }
        if (state_ == SessionState::Ready) {
            state_ = SessionState::Draining;
            close_requested_ = true;
            finalize = true;
        } else if (state_ == SessionState::Draining || state_ == SessionState::Quarantined) {
            close_requested_ = true;
            finalize = true;
        }
    }
    if (finalize) finalize_resources_if_idle();
    if (telemetry::enabled()) {
        const telemetry::CorrelationContext ctx = telemetry::current_context();
        emit_session_event(EF_TELEMETRY_EVENT_SESSION_CLOSED, ctx, telemetry_id_, key_, EF_OK,
                           0, 0, 0, EF_TELEMETRY_REASON_NONE, 0, nullptr, 0);
    }
    if (error != nullptr) error->clear();
    return EF_OK;
}

ef_status_t Session::quarantine(const char* reason, std::string* error) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (state_ == SessionState::Closed || state_ == SessionState::Unloaded ||
            state_ == SessionState::Loading) {
            return fail(error, EF_INVALID_STATE, "session cannot be quarantined in its current state");
        }
        if (state_ == SessionState::Quarantined) {
            if (error != nullptr) error->clear();
            return EF_OK;
        }
        state_ = SessionState::Quarantined;
        quarantine_reason_ = (reason != nullptr && reason[0] != '\0') ? reason : "explicit quarantine";
    }
    finalize_resources_if_idle();
    if (telemetry::enabled()) {
        const telemetry::CorrelationContext ctx = telemetry::current_context();
        emit_session_event(EF_TELEMETRY_EVENT_SESSION_QUARANTINED, ctx, telemetry_id_, key_, EF_OK,
                           0, 0, 0, EF_TELEMETRY_REASON_SESSION_QUARANTINED, 0, nullptr, 0);
    }
    if (error != nullptr) error->clear();
    return EF_OK;
}

ef_status_t Session::get_info(ef_session_info_t* out_info, std::string* error) {
    if (out_info == nullptr ||
        out_info->struct_size < sizeof(ef_session_info_t) ||
        out_info->struct_version != EF_SESSION_INFO_VERSION) {
        return fail(error, EF_INVALID_ARGUMENT, "session info output is null or invalid");
    }
    std::lock_guard<std::mutex> lock(mutex_);
    std::memset(out_info, 0, sizeof(*out_info));
    out_info->struct_size = sizeof(*out_info);
    out_info->struct_version = EF_SESSION_INFO_VERSION;
    key_.fill_public(&out_info->key);
    out_info->state = static_cast<ef_session_state_t>(state_);
    out_info->active_leases = active_leases_;
    out_info->max_active_leases = max_active_leases_;
    out_info->consecutive_failures = consecutive_failures_;
    out_info->load_attempt = static_cast<uint32_t>(load_attempt_);
    out_info->reserved_model_bytes = model_resource_id_.empty() ? 0 : model_estimate_;
    out_info->reserved_runtime_overhead_bytes =
        runtime_resource_id_.empty() ? 0 : runtime_estimate_;
    out_info->reserved_working_set_bytes = active_leases_ * working_set_estimate_;
    copy_cstr(out_info->quarantine_reason, sizeof out_info->quarantine_reason,
              quarantine_reason_);
    return EF_OK;
}

ef_status_t Session::input_spec(TensorSpec* out_spec, std::string* error) const {
    if (out_spec == nullptr) return fail(error, EF_INVALID_ARGUMENT, "spec output is null");
    std::lock_guard<std::mutex> lock(mutex_);
    if (!load_done_ || load_status_ != EF_OK) {
        return fail(error, EF_INVALID_STATE, "session is not loaded");
    }
    *out_spec = input_spec_;
    return EF_OK;
}

ef_status_t Session::output_spec(TensorSpec* out_spec, std::string* error) const {
    if (out_spec == nullptr) return fail(error, EF_INVALID_ARGUMENT, "spec output is null");
    std::lock_guard<std::mutex> lock(mutex_);
    if (!load_done_ || load_status_ != EF_OK) {
        return fail(error, EF_INVALID_STATE, "session is not loaded");
    }
    *out_spec = output_spec_;
    return EF_OK;
}

void Session::finalize_resources_if_idle() {
    std::unique_ptr<adapter::RuntimeAdapter> adapter_to_close;
    std::string model_rid;
    std::string runtime_rid;
    bool remove_from_pool = false;
    {
        std::unique_lock<std::mutex> exec_lock(execution_mutex_);
        std::unique_lock<std::mutex> lock(mutex_);
        if (state_ == SessionState::Closed || state_ == SessionState::Loading ||
            state_ == SessionState::Unloaded || state_ == SessionState::Ready) {
            return;
        }
        if (active_leases_ != 0) return;
        if (!resources_released_) {
            adapter_to_close = std::move(adapter_);
            model_rid = model_resource_id_;
            runtime_rid = runtime_resource_id_;
            model_resource_id_.clear();
            runtime_resource_id_.clear();
            resources_released_ = true;
        }
        const bool final_close =
            state_ == SessionState::Draining ||
            (state_ == SessionState::Quarantined && close_requested_);
        if (final_close) {
            state_ = SessionState::Closed;
            remove_from_pool = true;
        }
    }
    if (adapter_to_close) {
        std::string ignored;
        adapter_to_close->close(&ignored);
    }
    if (!model_rid.empty()) governor_->release_resource(model_rid);
    if (!runtime_rid.empty()) governor_->release_resource(runtime_rid);
    if (remove_from_pool) {
        auto manager = manager_.lock();
        if (manager) manager->remove_session(key_.digest, this);
    }
}

// ---------------------------------------------------------------------------
// SessionManager
// ---------------------------------------------------------------------------

ef_status_t SessionManager::create(
    const ef_session_manager_config_t& config,
    std::shared_ptr<model::ModelRegistry> registry,
    std::shared_ptr<SessionManager>* out_manager,
    std::string* error) {
    if (out_manager == nullptr) return fail(error, EF_INVALID_ARGUMENT, "manager output is null");
    *out_manager = nullptr;
    if (config.struct_size < sizeof(ef_session_manager_config_t) ||
        config.struct_version != EF_SESSION_MANAGER_CONFIG_VERSION || config.flags != 0) {
        return fail(error, EF_INVALID_ARGUMENT, "session manager config is invalid");
    }
    if (!registry) return fail(error, EF_INVALID_HANDLE, "invalid model registry handle");
    if (config.max_sessions < 1 || config.max_sessions > 64) {
        return fail(error, EF_INVALID_ARGUMENT, "max_sessions must be 1..64");
    }
    if (config.max_active_leases_per_session < 1 || config.max_active_leases_per_session > 16) {
        return fail(error, EF_INVALID_ARGUMENT, "max_active_leases_per_session must be 1..16");
    }
    if (config.max_concurrent_executions < 1 || config.max_concurrent_executions > 256) {
        return fail(error, EF_INVALID_ARGUMENT, "max_concurrent_executions must be 1..256");
    }
    if (config.quarantine_failure_threshold < 1) {
        return fail(error, EF_INVALID_ARGUMENT, "quarantine_failure_threshold must be >= 1");
    }
    if (config.memory_budget_bytes == 0 ||
        config.safety_reserve_bytes >= config.memory_budget_bytes) {
        return fail(error, EF_INVALID_ARGUMENT,
                    "memory_budget_bytes must be positive and exceed safety_reserve_bytes");
    }
    if (config.model_residency_estimate_bytes == 0 ||
        config.working_set_estimate_bytes == 0) {
        return fail(error, EF_INVALID_ARGUMENT,
                    "model_residency_estimate_bytes and working_set_estimate_bytes must be positive");
    }
    resource::BudgetInputs inputs;
    inputs.configured.available = true;
    inputs.configured.bytes = config.memory_budget_bytes;
    inputs.configured.source = "session-manager-config";
    inputs.advisory.available = true;
    inputs.advisory.bytes = config.memory_budget_bytes;
    inputs.advisory.source = "session-manager-config";
    inputs.safety_reserve = config.safety_reserve_bytes;
    const resource::BudgetResult budget = resource::compute_budget(inputs);
    if (!budget.ok) {
        return fail(error, EF_INVALID_ARGUMENT, budget.error.c_str());
    }
    auto manager = std::shared_ptr<SessionManager>(new SessionManager());
    manager->registry_ = std::move(registry);
    manager->governor_ = std::make_shared<resource::ResourceGovernor>(budget.snapshot);
    manager->max_sessions_ = config.max_sessions;
    manager->max_active_leases_per_session_ = config.max_active_leases_per_session;
    manager->max_concurrent_executions_ = config.max_concurrent_executions;
    manager->quarantine_failure_threshold_ = config.quarantine_failure_threshold;
    manager->model_estimate_ = config.model_residency_estimate_bytes;
    manager->runtime_estimate_ = config.runtime_overhead_estimate_bytes;
    manager->working_set_estimate_ = config.working_set_estimate_bytes;
    *out_manager = std::move(manager);
    return EF_OK;
}

ef_status_t SessionManager::open(
    const ef_runtime_resolution_t& resolution,
    const ef_session_open_options_t& options,
    std::shared_ptr<Session>* out_session,
    std::string* error) {
    if (out_session == nullptr) return fail(error, EF_INVALID_ARGUMENT, "session output is null");
    *out_session = nullptr;
    SessionKey key;
    ef_status_t status = build_session_key(resolution, options, &key, error);
    if (status != EF_OK) return status;

    std::shared_ptr<Session> session;
    bool creator = false;
    {
        std::unique_lock<std::mutex> lock(mutex_);
        if (shutting_down_) {
            return fail(error, EF_INVALID_STATE, "session manager is shutting down");
        }
        const auto found = pool_.find(key.digest);
        if (found != pool_.end()) {
            std::shared_ptr<Session> existing = found->second;
            const SessionState state = existing->state();
            if (state == SessionState::Loading) {
                single_flight_joins_++;
                lock.unlock();
                status = existing->wait_ready(error);
                if (status != EF_OK) return status;
                *out_session = existing;
                return EF_OK;
            }
            if (state == SessionState::Ready) {
                pool_hits_++;
                lock.unlock();
                if (telemetry::enabled()) {
                    emit_session_event(EF_TELEMETRY_EVENT_SESSION_OPEN,
                                       telemetry::current_context(), existing->telemetry_id(),
                                       existing->key(), EF_OK, 0, 0, 0,
                                       EF_TELEMETRY_REASON_NONE, 0, nullptr,
                                       model_estimate_ + runtime_estimate_);
                }
                *out_session = existing;
                return EF_OK;
            }
            if (state == SessionState::Draining) {
                return fail(error, EF_BUSY, "session key is draining");
            }
            if (state == SessionState::Quarantined) {
                return fail(error, EF_INVALID_STATE,
                            "session key is quarantined; close it before reopening");
            }
            pool_.erase(found);  // closed/unloaded stale entry
        }
        if (pool_.size() >= max_sessions_) {
            return fail(error, EF_QUOTA, "session pool capacity reached");
        }
        const uint64_t attempt = ++load_attempts_;
        session = std::make_shared<Session>(
            weak_from_this(), governor_, key, attempt,
            max_active_leases_per_session_, model_estimate_, runtime_estimate_,
            working_set_estimate_, quarantine_failure_threshold_);
        pool_[key.digest] = session;
        creator = true;
    }
    if (creator) {
        const uint64_t load_start = telemetry::enabled() ? session_now_ns() : 0;
        status = session->perform_load(registry_, resolution);
        const uint64_t load_duration = telemetry::enabled() ? session_now_ns() - load_start : 0;
        if (status != EF_OK) {
            std::string failure_message;
            (void)session->wait_ready(&failure_message);
            if (telemetry::enabled()) {
                emit_session_event(EF_TELEMETRY_EVENT_ERROR, telemetry::current_context(),
                                   session->telemetry_id(), session->key(), status, 0, 0,
                                   load_duration, EF_TELEMETRY_REASON_INTERNAL_ERROR, 0, nullptr,
                                   model_estimate_ + runtime_estimate_);
            }
            if (error != nullptr) *error = failure_message;
            session.reset();
            return status;
        }
        if (telemetry::enabled()) {
            emit_session_event(EF_TELEMETRY_EVENT_SESSION_OPEN, telemetry::current_context(),
                               session->telemetry_id(), session->key(), EF_OK, 0, 0,
                               load_duration, EF_TELEMETRY_REASON_NONE, 0, nullptr,
                               model_estimate_ + runtime_estimate_);
        }
        *out_session = session;
        return EF_OK;
    }
    return EF_INTERNAL_ERROR;
}

ef_status_t SessionManager::shutdown(std::string* error) {
    std::vector<std::shared_ptr<Session>> sessions;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        shutting_down_ = true;
        sessions.reserve(pool_.size());
        for (const auto& entry : pool_) sessions.push_back(entry.second);
    }
    for (const auto& session : sessions) {
        std::string ignored;
        (void)session->request_close(&ignored);
    }
    bool empty = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        empty = pool_.empty();
    }
    if (empty) {
        if (error != nullptr) error->clear();
        return EF_OK;
    }
    return fail(error, EF_BUSY, "sessions are still loading or draining");
}

ef_status_t SessionManager::apply_memory_pressure(uint32_t percent_reduction, std::string* error) {
    if (percent_reduction < 1 || percent_reduction > 100) {
        return fail(error, EF_INVALID_ARGUMENT, "percent_reduction must be 1..100");
    }
    const std::string pressure_error = governor_->apply_pressure(percent_reduction);
    if (!pressure_error.empty()) {
        return fail(error, EF_INVALID_ARGUMENT, pressure_error.c_str());
    }
    struct IdleCandidate {
        uint64_t tick;
        std::shared_ptr<Session> session;
    };
    std::vector<IdleCandidate> candidates;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        pressure_events_++;
        for (const auto& entry : pool_) {
            if (entry.second->state() == SessionState::Ready &&
                entry.second->active_leases() == 0) {
                candidates.push_back({entry.second->last_used_tick(), entry.second});
            }
        }
    }
    std::sort(candidates.begin(), candidates.end(),
              [](const IdleCandidate& left, const IdleCandidate& right) {
                  return left.tick < right.tick;
              });
    const uint64_t effective = governor_->budget().effective;
    std::vector<std::shared_ptr<Session>> evicted;
    for (const auto& candidate : candidates) {
        const resource::AccountingSnapshot snapshot = governor_->snapshot();
        if (snapshot.committed + snapshot.pending <= effective) break;
        std::string ignored;
        if (candidate.session->request_close(&ignored) == EF_OK) {
            evicted.push_back(candidate.session);
        }
    }
    if (telemetry::enabled()) {
        const telemetry::CorrelationContext ctx = telemetry::current_context();
        for (const auto& session : evicted) {
            emit_session_event(EF_TELEMETRY_EVENT_SESSION_EVICTED, ctx, session->telemetry_id(),
                               session->key(), EF_OK, 0, 0, 0,
                               EF_TELEMETRY_REASON_SESSION_EVICTED, 0, nullptr, 0);
        }
        auto event = telemetry::make_base_event(EF_TELEMETRY_EVENT_RESOURCE_PRESSURE, ctx);
        event.span_id = telemetry::next_span_id();
        event.status = EF_OK;
        event.reason_code = EF_TELEMETRY_REASON_MEMORY_PRESSURE;
        event.resource_estimate_bytes = effective;
        event.resource_provenance = EF_TELEMETRY_PROVENANCE_ESTIMATED;
        event.backend_observed = EF_TELEMETRY_BACKEND_UNKNOWN;
        telemetry::record_event(event);
    }
    if (error != nullptr) error->clear();
    return EF_OK;
}

ef_status_t SessionManager::stats(ef_session_manager_stats_t* out_stats, std::string* error) const {
    if (out_stats == nullptr ||
        out_stats->struct_size < sizeof(ef_session_manager_stats_t) ||
        out_stats->struct_version != EF_SESSION_MANAGER_STATS_VERSION) {
        return fail(error, EF_INVALID_ARGUMENT, "stats output is null or invalid");
    }
    std::memset(out_stats, 0, sizeof(*out_stats));
    out_stats->struct_size = sizeof(*out_stats);
    out_stats->struct_version = EF_SESSION_MANAGER_STATS_VERSION;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        out_stats->sessions_total = static_cast<uint32_t>(pool_.size());
        out_stats->sessions_closed = sessions_closed_;
        out_stats->active_executions = active_executions_;
        out_stats->max_active_executions_observed = max_active_executions_observed_;
        out_stats->load_attempts = load_attempts_;
        out_stats->pool_hits = pool_hits_;
        out_stats->single_flight_joins = single_flight_joins_;
        out_stats->load_failures = load_failures_;
        out_stats->pressure_events = pressure_events_;
        for (const auto& entry : pool_) {
            const SessionState state = entry.second->state();
            switch (state) {
                case SessionState::Loading: out_stats->sessions_loading++; break;
                case SessionState::Ready: out_stats->sessions_ready++; break;
                case SessionState::Draining: out_stats->sessions_draining++; break;
                case SessionState::Quarantined: out_stats->sessions_quarantined++; break;
                default: break;
            }
            out_stats->active_leases += entry.second->active_leases();
        }
    }
    const resource::BudgetSnapshot budget = governor_->budget();
    const resource::AccountingSnapshot accounting = governor_->snapshot();
    out_stats->budget_bytes = budget.effective;
    out_stats->committed_bytes = accounting.committed;
    out_stats->pending_bytes = accounting.pending;
    out_stats->accounted_bytes = accounting.committed + accounting.pending;
    out_stats->model_reserved_bytes =
        accounting.by_category[static_cast<std::size_t>(resource::ResourceCategory::SharedWeights)].total();
    out_stats->runtime_overhead_reserved_bytes =
        accounting.by_category[static_cast<std::size_t>(resource::ResourceCategory::RuntimeOverhead)].total();
    out_stats->working_set_reserved_bytes =
        accounting.by_category[static_cast<std::size_t>(resource::ResourceCategory::WorkingSetReservation)].total();
    return EF_OK;
}

bool SessionManager::try_begin_execution() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (active_executions_ >= max_concurrent_executions_) return false;
    active_executions_++;
    if (active_executions_ > max_active_executions_observed_) {
        max_active_executions_observed_ = active_executions_;
    }
    return true;
}

void SessionManager::end_execution() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (active_executions_ > 0) active_executions_--;
}

void SessionManager::remove_session(const std::string& key_digest, const Session* session) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto found = pool_.find(key_digest);
    if (found == pool_.end()) return;
    if (found->second.get() != session) return;
    pool_.erase(found);
    sessions_closed_++;
}

void SessionManager::note_load_failed() {
    std::lock_guard<std::mutex> lock(mutex_);
    load_failures_++;
}

}  // namespace edgeflow::session
