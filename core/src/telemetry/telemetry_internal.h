#pragma once

#include <edgeflow/ef_telemetry.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace edgeflow::telemetry {

struct HubConfig {
    bool enabled = false;
    bool export_enabled = false;
    uint32_t capacity = 256;
    uint32_t export_batch_max = 16;
    uint64_t export_min_interval_ns = 0;
    uint32_t sampling_divisor = 1;
};

struct CorrelationContext {
    uint64_t run_id = 0;
    uint64_t trace_id = 0;
    uint64_t parent_span_id = 0;
    uint64_t node_id = 0;
};

struct ValidateOutcome {
    ef_status_t status = EF_OK;
    ef_telemetry_validation_code_t code = EF_TELEMETRY_VALIDATION_OK;
    uint32_t field_id = 0;
};

// Closed schema/privacy validator. Also rejects foreign strings (paths, URLs,
// emails, whitespace/newlines, raw payload-like tokens) and non-hex digests.
ValidateOutcome validate_event(const ef_telemetry_event_t& event);

class TelemetryHub final : public std::enable_shared_from_this<TelemetryHub> {
public:
    explicit TelemetryHub(
        const HubConfig& config,
        std::function<uint64_t()> clock = {});
    ~TelemetryHub();

    bool enabled() const { return enabled_; }
    bool export_enabled() const { return config_.export_enabled; }
    const HubConfig& config() const { return config_; }
    uint32_t capacity() const { return config_.capacity; }

    ef_status_t record(const ef_telemetry_event_t& event, ValidateOutcome* out_validation = nullptr);
    ef_status_t snapshot(
        const ef_telemetry_query_t& query,
        ef_telemetry_event_t* out_records,
        uint32_t capacity,
        ef_telemetry_snapshot_info_t* out_info);
    ef_status_t report(ef_telemetry_report_t* out_report);
    ef_status_t inspect(ef_telemetry_inspector_t* out_inspector);
    ef_status_t inspect_run(uint64_t run_id, ef_telemetry_run_inspection_t* out_inspection);
    ef_status_t export_pull(
        char* out_buffer,
        size_t capacity,
        ef_telemetry_export_result_t* out_result);

private:
    struct Record {
        uint64_t sequence = 0;
        ef_telemetry_event_t event{};
    };
    struct Histogram {
        uint32_t sample_count = 0;
        uint64_t min_ns = 0;
        uint64_t max_ns = 0;
        uint64_t total_ns = 0;
        uint64_t counts[EF_TELEMETRY_HISTOGRAM_BUCKETS] = {0};
    };
    struct Metrics {
        uint64_t events_seen = 0;
        uint64_t events_accepted = 0;
        uint64_t dropped_invalid = 0;
        uint64_t dropped_overflow = 0;
        uint64_t dropped_sampled = 0;
        uint64_t event_counts[EF_TELEMETRY_EVENT_CODE_COUNT] = {0};
        uint64_t runs_started = 0, runs_completed = 0, runs_partial = 0, runs_failed = 0,
                 runs_cancelled = 0, runs_skipped = 0;
        uint64_t nodes_started = 0, nodes_succeeded = 0, nodes_failed = 0, nodes_cancelled = 0,
                 nodes_skipped = 0;
        uint64_t admission_total = 0, admission_admit = 0, admission_queue = 0,
                 admission_reject = 0;
        uint64_t tasks_started = 0, tasks_completed = 0, tasks_failed = 0, tasks_cancelled = 0;
        uint64_t session_opens = 0, session_executions = 0, session_evictions = 0,
                 session_closures = 0, session_quarantines = 0;
        uint64_t backend_unknown = 0, backend_known = 0;
        uint64_t resource_total = 0;
        uint32_t memory_provenance = EF_TELEMETRY_PROVENANCE_UNKNOWN;
        uint32_t last_backend = EF_TELEMETRY_BACKEND_UNKNOWN;
        uint32_t last_admission_outcome = 0;
        uint32_t last_admission_reason = 0;
        uint32_t last_failure_reason = 0;
        uint32_t last_reason = 0;
        ef_status_t last_status = EF_OK;
        uint64_t export_batches = 0;
        uint64_t export_records = 0;
        uint64_t export_bytes = 0;
        uint64_t export_rate_limited = 0;
        uint64_t export_rejected_invalid = 0;
        uint64_t export_missed = 0;
        uint64_t last_event_code = 0;
        uint64_t last_run_id = 0;
        uint64_t last_trace_id = 0;
        Histogram queue_wait;
        Histogram service_cold;
        Histogram service_warm;
        Histogram session_load;
        Histogram pipeline_latency;
    };

    static void add_sample(Histogram& hist, uint64_t value);
    static void fill_summary(
        const Histogram& hist,
        uint64_t dropped_total,
        ef_telemetry_latency_summary_t* out);
    void update_metrics_locked(const ef_telemetry_event_t& event);
    bool should_sample_locked(const ef_telemetry_event_t& event);
    bool format_record(const Record& record, std::string* out) const;

    HubConfig config_;
    bool enabled_ = false;
    std::function<uint64_t()> clock_;
    mutable std::mutex mutex_;
    std::vector<Record> records_; // pre-sized only when enabled
    size_t head_ = 0;
    size_t count_ = 0;
    uint64_t next_sequence_ = 1;
    uint64_t export_cursor_ = 0; // last exported sequence
    uint64_t last_export_ns_ = 0;
    uint64_t sampling_counter_ = 0;
    Metrics metrics_;
};

// Global active hub used by one-way owner instrumentation hooks. Disabled path
// checks an atomic and returns before locking/allocating.
void set_active_hub(const std::shared_ptr<TelemetryHub>& hub);
void clear_active_hub(const TelemetryHub* hub);
bool enabled();
void record_event(const ef_telemetry_event_t& event);
uint64_t next_span_id();
uint64_t next_object_id();

void set_current_context(const CorrelationContext& context);
CorrelationContext current_context();
void clear_current_context();

ef_telemetry_event_t make_base_event(ef_telemetry_event_code_t code, const CorrelationContext& ctx);
void finalize_timestamps(ef_telemetry_event_t* event, uint64_t monotonic_ns, uint64_t wall_unix_ns);
void copy_token(char* destination, size_t capacity, const std::string& source);

}  // namespace edgeflow::telemetry
