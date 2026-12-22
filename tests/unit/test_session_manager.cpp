// M4 unit tests — SessionManager state machine, single-flight load, leases,
// close/drain, quarantine, pool/memory limits and execution concurrency using
// a deterministic fake M3 RuntimeAdapter provider (ADR-0021).
#include "session/session_manager.h"
#include "session/session_tokens.h"

#include "adapter/runtime_provider.h"
#include "buffer/buffer.h"
#include "model/model_manifest.h"
#include "model/model_registry.h"
#include "model/sha256.h"
#include "resource/governor.h"
#include "runtime/runtime_capabilities.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

using edgeflow::Buffer;
using edgeflow::adapter::AdapterIdentity;
using edgeflow::adapter::AdapterState;
using edgeflow::adapter::PinnedModelArtifact;
using edgeflow::adapter::RuntimeAdapter;
using edgeflow::model::ManifestData;
using edgeflow::model::ModelRegistry;
using edgeflow::session::LeaseRecord;
using edgeflow::session::Session;
using edgeflow::session::SessionManager;
using edgeflow::session::SessionState;
using edgeflow::session::build_session_key;

#define CHECK(condition)                                                                     \
    do {                                                                                     \
        if (!(condition)) {                                                                  \
            std::fprintf(stderr, "CHECK FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            return 1;                                                                        \
        }                                                                                    \
    } while (0)

namespace {

namespace fs = std::filesystem;

struct FakeControl {
    std::mutex mutex;
    std::condition_variable cv;
    int validate_calls = 0;
    int load_calls = 0;
    int execute_calls = 0;
    int close_calls = 0;
    int open_adapters = 0;
    bool block_load = false;
    bool load_entered = false;
    bool release_load = false;
    bool fail_validate = false;
    ef_status_t validate_status = EF_INTEGRITY;
    bool fail_load = false;
    ef_status_t load_status = EF_RUNTIME_ERROR;
    bool execute_blocks = false;
    bool execute_entered = false;
    bool release_execute = false;
    bool fail_execute = false;
    ef_status_t execute_status = EF_RUNTIME_ERROR;
    int concurrent_executions = 0;
    int max_concurrent_executions = 0;
    std::vector<std::byte> output = {std::byte{8}, std::byte{7}, std::byte{6}, std::byte{5},
                                     std::byte{4}, std::byte{3}, std::byte{2}, std::byte{1}};
};

FakeControl g_control;

void reset_control() {
    std::lock_guard<std::mutex> lock(g_control.mutex);
    g_control.validate_calls = 0;
    g_control.load_calls = 0;
    g_control.execute_calls = 0;
    g_control.close_calls = 0;
    g_control.open_adapters = 0;
    g_control.block_load = false;
    g_control.load_entered = false;
    g_control.release_load = false;
    g_control.fail_validate = false;
    g_control.validate_status = EF_INTEGRITY;
    g_control.fail_load = false;
    g_control.load_status = EF_RUNTIME_ERROR;
    g_control.execute_blocks = false;
    g_control.execute_entered = false;
    g_control.release_execute = false;
    g_control.fail_execute = false;
    g_control.execute_status = EF_RUNTIME_ERROR;
    g_control.concurrent_executions = 0;
    g_control.max_concurrent_executions = 0;
}

bool wait_for_predicate(const std::function<bool()>& predicate, int timeout_ms = 5000) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (std::chrono::steady_clock::now() < deadline) {
        if (predicate()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return predicate();
}

bool wait_flag(std::function<bool()> check) { return wait_for_predicate(check); }

void signal_load_continue() {
    std::lock_guard<std::mutex> lock(g_control.mutex);
    g_control.release_load = true;
    g_control.cv.notify_all();
}

void signal_execute_continue() {
    std::lock_guard<std::mutex> lock(g_control.mutex);
    g_control.release_execute = true;
    g_control.cv.notify_all();
}

class FakeSessionAdapter final : public RuntimeAdapter {
public:
    FakeSessionAdapter() {
        input_spec_.dtype = EF_DTYPE_FLOAT32;
        input_spec_.rank = 2;
        input_spec_.shape[0] = 1;
        input_spec_.shape[1] = 4;
        input_spec_.element_count = 4;
        input_spec_.byte_count = 16;
        output_spec_.dtype = EF_DTYPE_FLOAT32;
        output_spec_.rank = 2;
        output_spec_.shape[0] = 1;
        output_spec_.shape[1] = 2;
        output_spec_.element_count = 2;
        output_spec_.byte_count = 8;
    }

    AdapterIdentity identity() const override {
        return AdapterIdentity{"fake-rt", "2.1.0", "2.1.0+abc"};
    }

    ef_status_t probe(ef_runtime_capabilities_t* out, std::string* error) override {
        if (state_ == AdapterState::Closed) {
            if (error) *error = "closed";
            return EF_INVALID_STATE;
        }
        if (!out) {
            if (error) *error = "null";
            return EF_INVALID_ARGUMENT;
        }
        std::memset(out, 0, sizeof *out);
        out->struct_size = sizeof *out;
        out->struct_version = EF_RUNTIME_CAPABILITIES_VERSION;
        return EF_OK;
    }

    ef_status_t validate(const PinnedModelArtifact& artifact, std::string* error) override {
        {
            std::lock_guard<std::mutex> lock(g_control.mutex);
            g_control.validate_calls++;
        }
        if (state_ != AdapterState::Created && state_ != AdapterState::Validated) {
            if (error) *error = "invalid state";
            return EF_INVALID_STATE;
        }
        bool fail = false;
        ef_status_t status = EF_OK;
        {
            std::lock_guard<std::mutex> lock(g_control.mutex);
            fail = g_control.fail_validate;
            status = g_control.validate_status;
        }
        if (fail) {
            if (error) *error = "fake validate failure";
            return status;
        }
        if (artifact.model_id.empty()) {
            if (error) *error = "empty";
            return EF_INVALID_ARGUMENT;
        }
        validated_ = artifact;
        state_ = AdapterState::Validated;
        return EF_OK;
    }

    ef_status_t load(const PinnedModelArtifact& artifact, std::string* error) override {
        if (state_ != AdapterState::Validated) {
            if (error) *error = "validate first";
            return EF_INVALID_STATE;
        }
        if (!same(artifact, validated_)) {
            if (error) *error = "pinned mismatch";
            return EF_INVALID_STATE;
        }
        std::unique_lock<std::mutex> lock(g_control.mutex);
        g_control.load_calls++;
        if (g_control.block_load) {
            g_control.load_entered = true;
            g_control.cv.notify_all();
            g_control.cv.wait(lock, [&]() { return g_control.release_load; });
        }
        if (g_control.fail_load) {
            if (error) *error = "fake load failure";
            return g_control.load_status;
        }
        g_control.open_adapters++;
        lock.unlock();
        state_ = AdapterState::Loaded;
        return EF_OK;
    }

    const edgeflow::TensorSpec& input_spec() const override { return input_spec_; }
    const edgeflow::TensorSpec& output_spec() const override { return output_spec_; }
    ef_status_t warm(std::string*) override { return state_ == AdapterState::Loaded ? EF_OK
                                                                                   : EF_INVALID_STATE; }

    ef_status_t execute(
        const Buffer&,
        std::shared_ptr<Buffer>* out_output,
        std::string* error) override {
        if (out_output) out_output->reset();
        if (state_ != AdapterState::Loaded) {
            if (error) *error = "not loaded";
            return EF_INVALID_STATE;
        }
        std::unique_lock<std::mutex> lock(g_control.mutex);
        g_control.execute_calls++;
        g_control.concurrent_executions++;
        if (g_control.concurrent_executions > g_control.max_concurrent_executions) {
            g_control.max_concurrent_executions = g_control.concurrent_executions;
        }
        if (g_control.execute_blocks) {
            g_control.execute_entered = true;
            g_control.cv.notify_all();
            g_control.cv.wait(lock, [&]() { return g_control.release_execute; });
        }
        if (g_control.fail_execute) {
            g_control.concurrent_executions--;
            if (error) *error = "fake execute failure";
            return g_control.execute_status;
        }
        const std::vector<std::byte> payload = g_control.output;
        g_control.concurrent_executions--;
        lock.unlock();
        if (out_output) {
            *out_output = Buffer::copy_from(payload.data(), payload.size());
        }
        return EF_OK;
    }

    ef_status_t close(std::string*) override {
        if (state_ == AdapterState::Closed) return EF_OK;
        std::lock_guard<std::mutex> lock(g_control.mutex);
        g_control.close_calls++;
        if (g_control.open_adapters > 0) g_control.open_adapters--;
        state_ = AdapterState::Closed;
        return EF_OK;
    }

    AdapterState state() const override { return state_; }

private:
    static bool same(const PinnedModelArtifact& left, const PinnedModelArtifact& right) {
        return left.model_id == right.model_id && left.version == right.version &&
               left.variant == right.variant &&
               left.manifest_digest == right.manifest_digest &&
               left.artifact_path == right.artifact_path &&
               left.artifact_sha256 == right.artifact_sha256 &&
               left.artifact_size == right.artifact_size && left.format == right.format;
    }

    edgeflow::TensorSpec input_spec_;
    edgeflow::TensorSpec output_spec_;
    PinnedModelArtifact validated_;
    AdapterState state_ = AdapterState::Created;
};

std::unique_ptr<RuntimeAdapter> make_fake_adapter() {
    return std::make_unique<FakeSessionAdapter>();
}

void fill_fake_caps(ef_runtime_capabilities_t* caps) {
    std::memset(caps, 0, sizeof *caps);
    caps->struct_size = sizeof *caps;
    caps->struct_version = EF_RUNTIME_CAPABILITIES_VERSION;
    std::strcpy(caps->runtime_id, "fake-rt");
    std::strcpy(caps->runtime_version, "2.1.0");
    std::strcpy(caps->build_id, "2.1.0+abc");
    std::strcpy(caps->report_version, "2.1.0+abc");
    caps->runtime_abi_version = 1;
    caps->runtime_major = 2;
    caps->runtime_minor = 1;
    caps->runtime_patch = 0;
    std::strcpy(caps->source, "fake session unit probe");
    caps->confidence = 50;
    caps->supported_format_count = 1;
    std::strcpy(caps->supported_formats[0], "pte");
    caps->supported_precision_count = 1;
    std::strcpy(caps->supported_precisions[0], "fp32");
    caps->supported_dtype_count = 1;
    caps->supported_dtypes[0] = EF_DTYPE_FLOAT32;
    caps->operator_inventory_known = 0;
    for (uint32_t i = 0; i < EF_MODEL_CAPABILITY_COUNT; ++i) {
        caps->capability_state[i] = EF_CAPABILITY_UNKNOWN;
    }
    caps->capability_state[0] = EF_CAPABILITY_SUPPORTED;
    std::strcpy(caps->configured_backend, "cpu");
    std::strcpy(caps->observed_backend, "unknown");
}

void fake_probe(ef_runtime_capabilities_t* out) {
    if (out == nullptr) return;
    fill_fake_caps(out);
}

std::string g_root;
std::shared_ptr<ModelRegistry> g_registry;
ManifestData g_manifest_v1;
ManifestData g_manifest_v2;
ef_runtime_capabilities_t g_caps;
std::string g_registry_error;

std::string sha256_hex(const std::string& bytes) {
    edgeflow::model::Sha256 hasher;
    hasher.update(bytes.data(), bytes.size());
    return hasher.hex_digest();
}

bool write_file(const std::string& path, const std::string& bytes) {
    std::ofstream out(path, std::ios::binary);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    return out.good();
}

ManifestData make_manifest(int64_t version, const std::string& artifact_sha, uint64_t size) {
    ManifestData manifest;
    manifest.model_id = "fake-model";
    manifest.version = version;
    manifest.variant = "fp32";
    manifest.precision = "fp32";
    manifest.backend = "cpu";
    manifest.quality = "full";
    manifest.license = "Apache-2.0";
    manifest.format = "pte";
    manifest.artifacts.push_back({"fake.pte", size, artifact_sha});
    manifest.input.dtype = EF_DTYPE_FLOAT32;
    manifest.input.rank = 2;
    manifest.input.dimensions[0] = 1;
    manifest.input.dimensions[1] = 4;
    manifest.output.dtype = EF_DTYPE_FLOAT32;
    manifest.output.rank = 2;
    manifest.output.dimensions[0] = 1;
    manifest.output.dimensions[1] = 2;
    manifest.min_abi_version = 1;
    manifest.min_runtime_major = 1;
    manifest.required_precision = "fp32";
    manifest.required_backend = "cpu";
    manifest.required_capabilities = EF_MODEL_CAP_CPU;
    manifest.digest = edgeflow::model::manifest_digest_hex(manifest);
    return manifest;
}

void fill_resolution(
    const ManifestData& manifest,
    ef_runtime_resolution_t* out,
    const char* snapshot_key = nullptr) {
    std::memset(out, 0, sizeof *out);
    out->struct_size = sizeof *out;
    out->struct_version = EF_RUNTIME_RESOLUTION_VERSION;
    std::snprintf(out->model_id, sizeof out->model_id, "%s", manifest.model_id.c_str());
    out->version = manifest.version;
    std::snprintf(out->variant, sizeof out->variant, "%s", manifest.variant.c_str());
    std::snprintf(out->manifest_digest, sizeof out->manifest_digest, "%s",
                  manifest.digest.c_str());
    std::snprintf(out->artifact_sha256, sizeof out->artifact_sha256, "%s",
                  manifest.artifacts[0].sha256.c_str());
    out->artifact_bytes = manifest.artifacts[0].size_bytes;
    std::snprintf(out->runtime_id, sizeof out->runtime_id, "%s", "fake-rt");
    std::snprintf(out->runtime_version, sizeof out->runtime_version, "%s", "2.1.0");
    std::snprintf(out->build_id, sizeof out->build_id, "%s", "2.1.0+abc");
    std::snprintf(out->snapshot_key, sizeof out->snapshot_key, "%s",
                  snapshot_key ? snapshot_key : g_caps.snapshot_key);
    out->state = EF_MODEL_STATE_INSTALLED;
    out->verdict = EF_MODEL_VERDICT_COMPATIBLE;
    out->reasons = 0;
    std::snprintf(out->detail, sizeof out->detail, "%s", "compatible");
}

ef_runtime_resolution_t g_resolution_v1;
ef_runtime_resolution_t g_resolution_v2;
ef_session_open_options_t g_options;
edgeflow::TensorSpec g_input_spec;
std::shared_ptr<Buffer> g_input_buffer;

struct ManagerFixture {
    std::shared_ptr<SessionManager> manager;
    std::string error;
};

ManagerFixture make_manager(
    uint32_t max_sessions = 4,
    uint32_t max_leases = 2,
    uint32_t max_concurrent = 2,
    uint32_t quarantine_threshold = 3,
    uint64_t budget = 20000,
    uint64_t safety = 2000,
    uint64_t model = 6000,
    uint64_t runtime = 1000,
    uint64_t working = 3000) {
    ef_session_manager_config_t config;
    std::memset(&config, 0, sizeof config);
    config.struct_size = sizeof config;
    config.struct_version = EF_SESSION_MANAGER_CONFIG_VERSION;
    config.max_sessions = max_sessions;
    config.max_active_leases_per_session = max_leases;
    config.max_concurrent_executions = max_concurrent;
    config.quarantine_failure_threshold = quarantine_threshold;
    config.memory_budget_bytes = budget;
    config.safety_reserve_bytes = safety;
    config.model_residency_estimate_bytes = model;
    config.runtime_overhead_estimate_bytes = runtime;
    config.working_set_estimate_bytes = working;
    ManagerFixture fixture;
    const ef_status_t status = SessionManager::create(config, g_registry, &fixture.manager,
                                                      &fixture.error);
    if (status != EF_OK) fixture.manager.reset();
    return fixture;
}

ef_status_t open_session(
    const std::shared_ptr<SessionManager>& manager,
    const ef_runtime_resolution_t& resolution,
    std::shared_ptr<Session>* out,
    std::string* error,
    const char* config = "sync-default") {
    ef_session_open_options_t options = g_options;
    options.execution_config = config;
    return manager->open(resolution, options, out, error);
}

ef_session_manager_stats_t manager_stats(const std::shared_ptr<SessionManager>& manager) {
    ef_session_manager_stats_t stats;
    std::memset(&stats, 0, sizeof stats);
    stats.struct_size = sizeof stats;
    stats.struct_version = EF_SESSION_MANAGER_STATS_VERSION;
    std::string error;
    (void)manager->stats(&stats, &error);
    return stats;
}

int test_single_flight_success() {
    reset_control();
    {
        std::lock_guard<std::mutex> lock(g_control.mutex);
        g_control.block_load = true;
    }
    ManagerFixture fixture = make_manager();
    CHECK(fixture.manager != nullptr);
    std::shared_ptr<Session> session_a;
    std::shared_ptr<Session> session_b;
    ef_status_t status_a = EF_INTERNAL_ERROR;
    ef_status_t status_b = EF_INTERNAL_ERROR;
    std::string error_a;
    std::string error_b;
    std::thread a([&]() {
        status_a = open_session(fixture.manager, g_resolution_v1, &session_a, &error_a);
    });
    CHECK(wait_flag([&]() {
        std::lock_guard<std::mutex> lock(g_control.mutex);
        return g_control.load_entered;
    }));
    std::thread b([&]() {
        status_b = open_session(fixture.manager, g_resolution_v1, &session_b, &error_b);
    });
    CHECK(wait_for_predicate([&]() {
        return manager_stats(fixture.manager).single_flight_joins == 1;
    }));
    const ef_session_manager_stats_t while_loading = manager_stats(fixture.manager);
    CHECK(while_loading.sessions_loading == 1);
    CHECK(while_loading.load_attempts == 1);
    signal_load_continue();
    a.join();
    b.join();
    CHECK(status_a == EF_OK && session_a != nullptr);
    CHECK(status_b == EF_OK && session_b != nullptr);
    CHECK(session_a == session_b);
    const ef_session_manager_stats_t stats = manager_stats(fixture.manager);
    CHECK(stats.load_attempts == 1);
    CHECK(stats.single_flight_joins == 1);
    CHECK(stats.pool_hits == 0);
    CHECK(stats.sessions_ready == 1);
    CHECK(stats.model_reserved_bytes == 6000);
    CHECK(stats.runtime_overhead_reserved_bytes == 1000);
    CHECK(stats.working_set_reserved_bytes == 0);
    CHECK(stats.budget_bytes == 18000);
    CHECK(stats.committed_bytes == 7000);
    {
        std::lock_guard<std::mutex> lock(g_control.mutex);
        CHECK(g_control.load_calls == 1);
        CHECK(g_control.open_adapters == 1);
    }
    session_b.reset();
    CHECK(manager_stats(fixture.manager).pool_hits == 0);
    std::shared_ptr<Session> session_c;
    CHECK(open_session(fixture.manager, g_resolution_v1, &session_c, nullptr) == EF_OK);
    CHECK(session_c == session_a);
    CHECK(manager_stats(fixture.manager).pool_hits == 1);
    CHECK(manager_stats(fixture.manager).load_attempts == 1);

    std::shared_ptr<LeaseRecord> lease;
    CHECK(session_c->acquire_lease(&lease, nullptr) == EF_OK);
    ef_session_info_t info;
    std::memset(&info, 0, sizeof info);
    info.struct_size = sizeof info;
    info.struct_version = EF_SESSION_INFO_VERSION;
    CHECK(session_c->get_info(&info, nullptr) == EF_OK);
    CHECK(info.state == EF_SESSION_STATE_READY);
    CHECK(info.active_leases == 1);
    CHECK(info.reserved_working_set_bytes == 3000);
    CHECK(info.reserved_model_bytes == 6000);
    CHECK(info.reserved_runtime_overhead_bytes == 1000);
    CHECK(manager_stats(fixture.manager).accounted_bytes == 10000);
    CHECK(session_c->release_lease(*lease, nullptr) == EF_OK);
    CHECK(manager_stats(fixture.manager).accounted_bytes == 7000);
    CHECK(session_c->release_lease(*lease, nullptr) == EF_INVALID_HANDLE);
    lease.reset();

    CHECK(session_c->request_close(nullptr) == EF_OK);
    CHECK(session_c->state() == SessionState::Closed);
    CHECK(manager_stats(fixture.manager).sessions_total == 0);
    CHECK(manager_stats(fixture.manager).accounted_bytes == 0);
    {
        std::lock_guard<std::mutex> lock(g_control.mutex);
        CHECK(g_control.close_calls == 1);
        CHECK(g_control.open_adapters == 0);
    }
    return 0;
}

int test_single_flight_failure_shared() {
    reset_control();
    {
        std::lock_guard<std::mutex> lock(g_control.mutex);
        g_control.block_load = true;
        g_control.fail_load = true;
    }
    ManagerFixture fixture = make_manager();
    CHECK(fixture.manager != nullptr);
    std::shared_ptr<Session> sa;
    std::shared_ptr<Session> sb;
    ef_status_t status_a = EF_OK;
    ef_status_t status_b = EF_OK;
    std::string error_a;
    std::string error_b;
    std::thread a([&]() {
        status_a = open_session(fixture.manager, g_resolution_v1, &sa, &error_a);
    });
    CHECK(wait_flag([&]() {
        std::lock_guard<std::mutex> lock(g_control.mutex);
        return g_control.load_entered;
    }));
    std::thread b([&]() {
        status_b = open_session(fixture.manager, g_resolution_v1, &sb, &error_b);
    });
    CHECK(wait_for_predicate([&]() {
        return manager_stats(fixture.manager).single_flight_joins == 1;
    }));
    signal_load_continue();
    a.join();
    b.join();
    CHECK(status_a == EF_RUNTIME_ERROR);
    CHECK(status_b == EF_RUNTIME_ERROR);
    CHECK(!error_a.empty() && error_a == error_b);
    CHECK(sa == nullptr && sb == nullptr);
    ef_session_manager_stats_t stats = manager_stats(fixture.manager);
    CHECK(stats.load_attempts == 1);
    CHECK(stats.load_failures == 1);
    CHECK(stats.sessions_total == 0);
    CHECK(stats.accounted_bytes == 0);
    {
        std::lock_guard<std::mutex> lock(g_control.mutex);
        CHECK(g_control.open_adapters == 0);
        CHECK(g_control.close_calls == 1);
        g_control.fail_load = false;
        g_control.block_load = false;
        g_control.release_load = false;
    }
    std::shared_ptr<Session> recovered;
    CHECK(open_session(fixture.manager, g_resolution_v1, &recovered, nullptr) == EF_OK);
    CHECK(recovered != nullptr && recovered->state() == SessionState::Ready);
    stats = manager_stats(fixture.manager);
    CHECK(stats.load_attempts == 2);
    CHECK(stats.load_failures == 1);
    CHECK(stats.sessions_ready == 1);
    CHECK(recovered->request_close(nullptr) == EF_OK);
    CHECK(manager_stats(fixture.manager).accounted_bytes == 0);
    return 0;
}

int test_pool_limits_and_distinct_keys() {
    reset_control();
    ManagerFixture fixture = make_manager(1);
    CHECK(fixture.manager != nullptr);
    std::shared_ptr<Session> first;
    CHECK(open_session(fixture.manager, g_resolution_v1, &first, nullptr) == EF_OK);
    ef_session_manager_stats_t stats = manager_stats(fixture.manager);
    CHECK(stats.sessions_total == 1 && stats.sessions_ready == 1);
    CHECK(stats.load_attempts == 1);

    std::shared_ptr<Session> same;
    CHECK(open_session(fixture.manager, g_resolution_v1, &same, nullptr) == EF_OK);
    CHECK(same == first);
    stats = manager_stats(fixture.manager);
    CHECK(stats.pool_hits == 1);
    CHECK(stats.load_attempts == 1);

    std::string error;
    std::shared_ptr<Session> other;
    CHECK(open_session(fixture.manager, g_resolution_v1, &other, &error, "sync-alt") == EF_QUOTA);
    CHECK(other == nullptr);
    CHECK(error.find("pool") != std::string::npos);
    CHECK(manager_stats(fixture.manager).load_attempts == 1);

    CHECK(first->request_close(nullptr) == EF_OK);
    CHECK(manager_stats(fixture.manager).sessions_total == 0);
    CHECK(open_session(fixture.manager, g_resolution_v1, &other, nullptr, "sync-alt") == EF_OK);
    CHECK(other != nullptr);
    edgeflow::session::SessionKey key1;
    edgeflow::session::SessionKey key2;
    CHECK(build_session_key(g_resolution_v1, g_options, &key1, nullptr) == EF_OK);
    g_options.execution_config = "sync-alt";
    CHECK(build_session_key(g_resolution_v1, g_options, &key2, nullptr) == EF_OK);
    g_options.execution_config = "sync-default";
    CHECK(key1.digest != key2.digest);
    CHECK(manager_stats(fixture.manager).load_attempts == 2);
    CHECK(other->request_close(nullptr) == EF_OK);
    return 0;
}

int test_close_drain_two_leases() {
    reset_control();
    ManagerFixture fixture = make_manager(2, 2);
    CHECK(fixture.manager != nullptr);
    std::shared_ptr<Session> session;
    CHECK(open_session(fixture.manager, g_resolution_v1, &session, nullptr) == EF_OK);
    std::shared_ptr<LeaseRecord> lease1;
    std::shared_ptr<LeaseRecord> lease2;
    std::shared_ptr<LeaseRecord> lease3;
    CHECK(session->acquire_lease(&lease1, nullptr) == EF_OK);
    CHECK(session->acquire_lease(&lease2, nullptr) == EF_OK);
    CHECK(session->acquire_lease(&lease3, nullptr) == EF_BUSY);
    CHECK(lease3 == nullptr);
    CHECK(manager_stats(fixture.manager).active_leases == 2);
    CHECK(manager_stats(fixture.manager).accounted_bytes == 13000);

    std::shared_ptr<Buffer> output1;
    CHECK(session->execute_with_lease(*lease1, g_input_spec, *g_input_buffer, &output1,
                                      nullptr) == EF_OK);
    CHECK(output1 && output1->size() == g_control.output.size());
    CHECK(std::memcmp(output1->data(), g_control.output.data(), g_control.output.size()) == 0);

    CHECK(session->request_close(nullptr) == EF_OK);
    CHECK(session->state() == SessionState::Draining);
    std::shared_ptr<LeaseRecord> blocked;
    CHECK(session->acquire_lease(&blocked, nullptr) == EF_BUSY);
    CHECK(blocked == nullptr);

    std::shared_ptr<Buffer> output2;
    CHECK(session->execute_with_lease(*lease2, g_input_spec, *g_input_buffer, &output2,
                                      nullptr) == EF_OK);
    CHECK(output2 != nullptr);
    CHECK(session->release_lease(*lease2, nullptr) == EF_OK);
    CHECK(session->state() == SessionState::Draining);
    {
        std::lock_guard<std::mutex> lock(g_control.mutex);
        CHECK(g_control.close_calls == 0);
        CHECK(g_control.open_adapters == 1);
    }
    CHECK(manager_stats(fixture.manager).working_set_reserved_bytes == 3000);
    CHECK(session->release_lease(*lease1, nullptr) == EF_OK);
    CHECK(session->state() == SessionState::Closed);
    CHECK(manager_stats(fixture.manager).sessions_total == 0);
    CHECK(manager_stats(fixture.manager).accounted_bytes == 0);
    CHECK(manager_stats(fixture.manager).active_leases == 0);
    {
        std::lock_guard<std::mutex> lock(g_control.mutex);
        CHECK(g_control.close_calls == 1);
        CHECK(g_control.open_adapters == 0);
    }
    // Originally owned outputs remain readable after session close.
    CHECK(std::memcmp(output1->data(), g_control.output.data(), g_control.output.size()) == 0);
    CHECK(output2 && output2->size() == 8);
    CHECK(session->release_lease(*lease1, nullptr) == EF_INVALID_HANDLE);
    CHECK(session->request_close(nullptr) == EF_OK);
    return 0;
}

int test_close_during_load_shutdown() {
    reset_control();
    {
        std::lock_guard<std::mutex> lock(g_control.mutex);
        g_control.block_load = true;
    }
    ManagerFixture fixture = make_manager();
    CHECK(fixture.manager != nullptr);
    std::shared_ptr<Session> session;
    ef_status_t status = EF_OK;
    std::string error;
    std::thread loader([&]() {
        status = open_session(fixture.manager, g_resolution_v1, &session, &error);
    });
    CHECK(wait_flag([&]() {
        std::lock_guard<std::mutex> lock(g_control.mutex);
        return g_control.load_entered;
    }));
    std::string shutdown_error;
    CHECK(fixture.manager->shutdown(&shutdown_error) == EF_BUSY);
    signal_load_continue();
    loader.join();
    CHECK(status == EF_INVALID_STATE);
    CHECK(session == nullptr);
    CHECK(error.find("closed") != std::string::npos);
    const ef_session_manager_stats_t stats = manager_stats(fixture.manager);
    CHECK(stats.sessions_total == 0);
    CHECK(stats.load_failures == 1);
    CHECK(stats.accounted_bytes == 0);
    {
        std::lock_guard<std::mutex> lock(g_control.mutex);
        CHECK(g_control.close_calls == 1);
        CHECK(g_control.open_adapters == 0);
    }
    CHECK(fixture.manager->shutdown(&shutdown_error) == EF_OK);
    return 0;
}

int test_quarantine_and_recovery() {
    reset_control();
    ManagerFixture fixture = make_manager(2, 2, 2, 2);
    CHECK(fixture.manager != nullptr);
    std::shared_ptr<Session> session;
    CHECK(open_session(fixture.manager, g_resolution_v1, &session, nullptr) == EF_OK);
    {
        std::lock_guard<std::mutex> lock(g_control.mutex);
        g_control.fail_execute = true;
        g_control.execute_status = EF_RUNTIME_ERROR;
    }
    std::shared_ptr<Buffer> output;
    CHECK(session->execute(g_input_spec, *g_input_buffer, &output, nullptr) == EF_RUNTIME_ERROR);
    CHECK(output == nullptr);
    CHECK(session->state() == SessionState::Ready);
    CHECK(session->execute(g_input_spec, *g_input_buffer, &output, nullptr) == EF_RUNTIME_ERROR);
    CHECK(session->state() == SessionState::Quarantined);
    ef_session_info_t info;
    std::memset(&info, 0, sizeof info);
    info.struct_size = sizeof info;
    info.struct_version = EF_SESSION_INFO_VERSION;
    CHECK(session->get_info(&info, nullptr) == EF_OK);
    CHECK(info.consecutive_failures == 2);
    CHECK(info.quarantine_reason[0] != '\0');
    CHECK(info.reserved_model_bytes == 0);
    CHECK(manager_stats(fixture.manager).accounted_bytes == 0);
    {
        std::lock_guard<std::mutex> lock(g_control.mutex);
        CHECK(g_control.close_calls == 1);
        CHECK(g_control.open_adapters == 0);
    }
    std::shared_ptr<LeaseRecord> lease;
    CHECK(session->acquire_lease(&lease, nullptr) == EF_INVALID_STATE);
    std::shared_ptr<Session> blocked_open;
    CHECK(open_session(fixture.manager, g_resolution_v1, &blocked_open, nullptr) ==
          EF_INVALID_STATE);
    CHECK(manager_stats(fixture.manager).sessions_quarantined == 1);
    CHECK(session->request_close(nullptr) == EF_OK);
    CHECK(session->state() == SessionState::Closed);
    CHECK(manager_stats(fixture.manager).sessions_total == 0);

    {
        std::lock_guard<std::mutex> lock(g_control.mutex);
        g_control.fail_execute = false;
    }
    std::shared_ptr<Session> fresh;
    CHECK(open_session(fixture.manager, g_resolution_v1, &fresh, nullptr) == EF_OK);
    CHECK(fresh != nullptr && fresh->state() == SessionState::Ready);
    CHECK(manager_stats(fixture.manager).load_attempts == 2);
    CHECK(fresh->execute(g_input_spec, *g_input_buffer, &output, nullptr) == EF_OK);
    CHECK(output != nullptr);
    CHECK(fresh->request_close(nullptr) == EF_OK);
    return 0;
}

int test_memory_budget_and_pressure() {
    reset_control();
    // budget 20000 - reserve 2000 = effective 18000; per session 6000+1000=7000;
    // working set 3000 per lease.
    ManagerFixture fixture = make_manager(2, 2, 2, 3, 20000, 2000, 6000, 1000, 3000);
    CHECK(fixture.manager != nullptr);
    std::shared_ptr<Session> s1;
    std::shared_ptr<Session> s2;
    std::shared_ptr<Session> s3;
    CHECK(open_session(fixture.manager, g_resolution_v1, &s1, nullptr) == EF_OK);
    CHECK(open_session(fixture.manager, g_resolution_v1, &s2, nullptr, "sync-alt") == EF_OK);
    ef_session_manager_stats_t stats = manager_stats(fixture.manager);
    CHECK(stats.sessions_ready == 2);
    CHECK(stats.committed_bytes == 14000);
    CHECK(stats.model_reserved_bytes == 12000);
    CHECK(stats.runtime_overhead_reserved_bytes == 2000);
    CHECK(stats.accounted_bytes == 14000);
    CHECK(stats.budget_bytes == 18000);

    std::shared_ptr<LeaseRecord> lease1;
    std::shared_ptr<LeaseRecord> lease2;
    CHECK(s1->acquire_lease(&lease1, nullptr) == EF_OK);
    stats = manager_stats(fixture.manager);
    CHECK(stats.working_set_reserved_bytes == 3000);
    CHECK(stats.accounted_bytes == 17000);
    // 17000 + 3000 > 18000 -> explicit EF_QUOTA before dispatch.
    std::string quota_error;
    CHECK(s2->acquire_lease(&lease2, &quota_error) == EF_QUOTA);
    CHECK(lease2 == nullptr);
    CHECK(quota_error.find("budget") != std::string::npos);
    CHECK(manager_stats(fixture.manager).active_leases == 1);
    CHECK(s1->release_lease(*lease1, nullptr) == EF_OK);
    lease1.reset();
    CHECK(s2->acquire_lease(&lease2, nullptr) == EF_OK);

    // Pressure: effective drops 40% -> 10800. Idle s1 is evicted, leased s2 stays.
    CHECK(fixture.manager->apply_memory_pressure(40, nullptr) == EF_OK);
    stats = manager_stats(fixture.manager);
    CHECK(stats.budget_bytes == 10800);
    CHECK(stats.pressure_events == 1);
    CHECK(s1->state() == SessionState::Closed);
    CHECK(s2->state() == SessionState::Ready);
    CHECK(stats.sessions_ready == 1);
    CHECK(stats.active_leases == 1);
    CHECK(stats.working_set_reserved_bytes == 3000);
    CHECK(stats.model_reserved_bytes == 6000);
    CHECK(stats.accounted_bytes == 10000);
    // Future admission is tightened: no new session/lease above 10800.
    std::string tight_error;
    CHECK(s2->acquire_lease(&lease1, &tight_error) == EF_QUOTA);
    lease1.reset();
    std::string open_error;
    CHECK(open_session(fixture.manager, g_resolution_v1, &s3, &open_error) == EF_QUOTA);
    CHECK(s3 == nullptr);
    CHECK(open_error.find("budget") != std::string::npos);
    CHECK(s2->release_lease(*lease2, nullptr) == EF_OK);
    lease2.reset();
    stats = manager_stats(fixture.manager);
    CHECK(stats.accounted_bytes == 7000);
    CHECK(s2->request_close(nullptr) == EF_OK);
    CHECK(manager_stats(fixture.manager).accounted_bytes == 0);
    CHECK(manager_stats(fixture.manager).sessions_total == 0);
    CHECK(open_session(fixture.manager, g_resolution_v1, &s3, nullptr) == EF_OK);
    CHECK(s3 != nullptr);
    CHECK(s3->request_close(nullptr) == EF_OK);
    return 0;
}

int test_execution_concurrency_and_serialization() {
    reset_control();
    {
        std::lock_guard<std::mutex> lock(g_control.mutex);
        g_control.execute_blocks = true;
    }
    ManagerFixture fixture = make_manager(2, 2, 1);
    CHECK(fixture.manager != nullptr);
    std::shared_ptr<Session> session;
    CHECK(open_session(fixture.manager, g_resolution_v1, &session, nullptr) == EF_OK);
    std::shared_ptr<LeaseRecord> lease_a;
    std::shared_ptr<LeaseRecord> lease_b;
    CHECK(session->acquire_lease(&lease_a, nullptr) == EF_OK);
    CHECK(session->acquire_lease(&lease_b, nullptr) == EF_OK);
    std::shared_ptr<Buffer> out_a;
    std::shared_ptr<Buffer> out_b;
    ef_status_t status_a = EF_INTERNAL_ERROR;
    std::thread a([&]() {
        status_a = session->execute_with_lease(*lease_a, g_input_spec, *g_input_buffer, &out_a,
                                               nullptr);
    });
    CHECK(wait_flag([&]() {
        std::lock_guard<std::mutex> lock(g_control.mutex);
        return g_control.execute_entered;
    }));
    const ef_session_manager_stats_t busy = manager_stats(fixture.manager);
    CHECK(busy.active_executions == 1);
    CHECK(session->execute_with_lease(*lease_b, g_input_spec, *g_input_buffer, &out_b,
                                      nullptr) == EF_BUSY);
    CHECK(out_b == nullptr);
    CHECK(manager_stats(fixture.manager).max_active_executions_observed == 1);
    signal_execute_continue();
    a.join();
    CHECK(status_a == EF_OK);
    CHECK(out_a != nullptr);
    {
        std::lock_guard<std::mutex> lock(g_control.mutex);
        g_control.execute_blocks = false;
        g_control.release_execute = false;
    }
    CHECK(session->execute_with_lease(*lease_b, g_input_spec, *g_input_buffer, &out_b,
                                      nullptr) == EF_OK);
    CHECK(out_b != nullptr);
    CHECK(manager_stats(fixture.manager).active_executions == 0);
    {
        std::lock_guard<std::mutex> lock(g_control.mutex);
        CHECK(g_control.max_concurrent_executions == 1);
    }
    CHECK(session->release_lease(*lease_a, nullptr) == EF_OK);
    CHECK(session->release_lease(*lease_b, nullptr) == EF_OK);
    CHECK(session->request_close(nullptr) == EF_OK);
    return 0;
}

int test_versions_distinct_and_failure_cleanup() {
    reset_control();
    ManagerFixture fixture = make_manager(3, 2, 2, 3, 40000, 2000, 6000, 1000, 3000);
    CHECK(fixture.manager != nullptr);
    std::shared_ptr<Session> v1;
    std::shared_ptr<Session> v2;
    CHECK(open_session(fixture.manager, g_resolution_v1, &v1, nullptr) == EF_OK);
    CHECK(open_session(fixture.manager, g_resolution_v2, &v2, nullptr) == EF_OK);
    CHECK(v1 != v2);
    CHECK(v1->key().digest != v2->key().digest);
    CHECK(manager_stats(fixture.manager).sessions_ready == 2);
    CHECK(manager_stats(fixture.manager).load_attempts == 2);
    CHECK(v1->request_close(nullptr) == EF_OK);
    CHECK(v1->state() == SessionState::Closed);
    CHECK(v2->state() == SessionState::Ready);
    std::shared_ptr<Buffer> output;
    CHECK(v2->execute(g_input_spec, *g_input_buffer, &output, nullptr) == EF_OK);
    CHECK(output != nullptr);
    CHECK(v2->request_close(nullptr) == EF_OK);

    // Validate failure cleans up reservations and adapter once.
    reset_control();
    {
        std::lock_guard<std::mutex> lock(g_control.mutex);
        g_control.fail_validate = true;
        g_control.validate_status = EF_INTEGRITY;
    }
    std::shared_ptr<Session> failed;
    std::string error;
    CHECK(open_session(fixture.manager, g_resolution_v1, &failed, &error) == EF_INTEGRITY);
    CHECK(failed == nullptr);
    CHECK(manager_stats(fixture.manager).accounted_bytes == 0);
    CHECK(manager_stats(fixture.manager).sessions_total == 0);
    {
        std::lock_guard<std::mutex> lock(g_control.mutex);
        CHECK(g_control.close_calls == 1);
        CHECK(g_control.open_adapters == 0);
    }
    {
        std::lock_guard<std::mutex> lock(g_control.mutex);
        g_control.fail_validate = false;
    }
    // Stale digest resolution fails before reservations/output publication.
    ef_runtime_resolution_t stale = g_resolution_v1;
    std::snprintf(stale.manifest_digest, sizeof stale.manifest_digest, "%s",
                  "0000000000000000000000000000000000000000000000000000000000000000");
    CHECK(open_session(fixture.manager, stale, &failed, &error) == EF_STALE);
    CHECK(failed == nullptr);
    CHECK(manager_stats(fixture.manager).accounted_bytes == 0);
    // Malformed open options.
    ef_session_open_options_t bad_options = g_options;
    bad_options.device_platform = "bad platform";
    std::shared_ptr<Session> rejected;
    CHECK(fixture.manager->open(g_resolution_v1, bad_options, &rejected, &error) ==
          EF_INVALID_ARGUMENT);
    CHECK(rejected == nullptr);
    return 0;
}

}  // namespace

int main() {
    using namespace edgeflow::model;
    g_root = (fs::temp_directory_path() /
              (std::string("edgeflow-m4-unit-") + std::to_string(static_cast<long long>(::getpid()))))
                 .string();
    std::error_code ec;
    fs::remove_all(g_root, ec);
    fs::create_directories(g_root, ec);

    const std::string artifact_bytes = "FAKE-ARTIFACT-BYTES";
    const std::string artifact_path = (fs::path(g_root) / "source.pte").string();
    if (!write_file(artifact_path, artifact_bytes)) return 2;
    const std::string artifact_sha = sha256_hex(artifact_bytes);
    g_manifest_v1 = make_manifest(1, artifact_sha, artifact_bytes.size());
    g_manifest_v2 = make_manifest(2, artifact_sha, artifact_bytes.size());

    const std::string registry_root = (fs::path(g_root) / "registry").string();
    std::string error;
    if (ModelRegistry::create(registry_root, 0, &g_registry, &error) != EF_OK) {
        std::fprintf(stderr, "registry create failed: %s\n", error.c_str());
        return 2;
    }
    Record record;
    if (g_registry->import_file(g_manifest_v1, nullptr, artifact_path, &record, &error) != EF_OK) {
        std::fprintf(stderr, "import v1 failed: %s\n", error.c_str());
        return 2;
    }
    if (record.state != EF_MODEL_STATE_INSTALLED) return 2;
    if (g_registry->import_file(g_manifest_v2, nullptr, artifact_path, &record, &error) != EF_OK) {
        std::fprintf(stderr, "import v2 failed: %s\n", error.c_str());
        return 2;
    }

    fill_fake_caps(&g_caps);
    if (edgeflow::runtime::finalize_capabilities(&g_caps, &error) != EF_OK) return 2;
    fill_resolution(g_manifest_v1, &g_resolution_v1);
    fill_resolution(g_manifest_v2, &g_resolution_v2);
    std::memset(&g_options, 0, sizeof g_options);
    g_options.struct_size = sizeof g_options;
    g_options.struct_version = EF_SESSION_OPEN_OPTIONS_VERSION;
    g_options.device_platform = "host-macos-arm64";
    g_options.execution_config = "sync-default";
    g_options.precision = "fp32";
    g_options.backend = "cpu";
    g_input_spec.dtype = EF_DTYPE_FLOAT32;
    g_input_spec.rank = 2;
    g_input_spec.shape[0] = 1;
    g_input_spec.shape[1] = 4;
    g_input_spec.element_count = 4;
    g_input_spec.byte_count = 16;
    const std::vector<std::byte> input_bytes(16, std::byte{1});
    g_input_buffer = Buffer::copy_from(input_bytes.data(), input_bytes.size());

    edgeflow::adapter::set_runtime_provider(&make_fake_adapter, &fake_probe);
    int result = 0;
    if (test_single_flight_success() != 0) result = 1;
    else if (test_single_flight_failure_shared() != 0) result = 1;
    else if (test_pool_limits_and_distinct_keys() != 0) result = 1;
    else if (test_close_drain_two_leases() != 0) result = 1;
    else if (test_close_during_load_shutdown() != 0) result = 1;
    else if (test_quarantine_and_recovery() != 0) result = 1;
    else if (test_memory_budget_and_pressure() != 0) result = 1;
    else if (test_execution_concurrency_and_serialization() != 0) result = 1;
    else if (test_versions_distinct_and_failure_cleanup() != 0) result = 1;
    edgeflow::adapter::clear_runtime_provider();
    fs::remove_all(g_root, ec);
    if (result == 0) {
        std::printf("M4 session manager unit OK\n");
    }
    return result;
}
