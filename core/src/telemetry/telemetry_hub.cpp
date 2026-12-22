#include "telemetry/telemetry_internal.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <limits>
#include <sstream>

namespace edgeflow::telemetry {
namespace {

constexpr uint64_t kHistogramUpperNs[EF_TELEMETRY_HISTOGRAM_BUCKETS] = {
    100'000ull,       // 0.1 ms
    500'000ull,       // 0.5 ms
    1'000'000ull,     // 1 ms
    2'500'000ull,     // 2.5 ms
    5'000'000ull,     // 5 ms
    10'000'000ull,    // 10 ms
    25'000'000ull,    // 25 ms
    50'000'000ull,    // 50 ms
    100'000'000ull,   // 100 ms
    250'000'000ull,   // 250 ms
    1'000'000'000ull, // 1 s
    std::numeric_limits<uint64_t>::max(), // >= 1 s overflow bucket
};

uint64_t monotonic_now_ns() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

uint64_t wall_now_unix() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count());
}

bool valid_hex64(const char* data, size_t capacity) {
    const void* end = std::memchr(data, '\0', capacity);
    if (end == nullptr) return false;
    const size_t length = static_cast<const char*>(end) - data;
    if (length == 0) return true; // empty allowed = absent
    if (length != EF_MODEL_DIGEST_HEX) return false;
    for (size_t i = 0; i < length; ++i) {
        const unsigned char c = static_cast<unsigned char>(data[i]);
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}

bool valid_token(const char* data, size_t capacity, bool allow_empty) {
    const void* end = std::memchr(data, '\0', capacity);
    if (end == nullptr) return false;
    const size_t length = static_cast<const char*>(end) - data;
    if (length == 0) return allow_empty;
    for (size_t i = 0; i < length; ++i) {
        const unsigned char c = static_cast<unsigned char>(data[i]);
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-' ||
                        c == '+' || c == ':';
        if (!ok) return false;
    }
    return true;
}

ValidateOutcome invalid(uint32_t field, ef_telemetry_validation_code_t code,
                        ef_status_t status) {
    ValidateOutcome outcome;
    outcome.status = status;
    outcome.code = code;
    outcome.field_id = field;
    return outcome;
}

std::string number_or_zero(const uint64_t* values, uint32_t count) {
    std::ostringstream out;
    for (uint32_t i = 0; i < count && i < EF_MAX_TENSOR_RANK; ++i) {
        if (i != 0) out << ',';
        out << values[i];
    }
    return out.str();
}

}  // namespace

ValidateOutcome validate_event(const ef_telemetry_event_t& event) {
    if (event.struct_size < sizeof(ef_telemetry_event_t)) {
        return invalid(1, EF_TELEMETRY_VALIDATION_INVALID_FIELD, EF_INVALID_ARGUMENT);
    }
    if (event.struct_version != EF_TELEMETRY_EVENT_VERSION) {
        return invalid(2, EF_TELEMETRY_VALIDATION_UNSUPPORTED_SCHEMA, EF_NOT_SUPPORTED);
    }
    if ((event.flags & ~EF_TELEMETRY_EVENT_FLAG_ALLOWED_MASK) != 0 || event.reserved0 != 0) {
        return invalid(3, EF_TELEMETRY_VALIDATION_INVALID_FIELD, EF_INVALID_ARGUMENT);
    }
    if (event.event_code < EF_TELEMETRY_EVENT_RUN_START ||
        event.event_code > EF_TELEMETRY_EVENT_EXPORT_STATUS) {
        return invalid(4, EF_TELEMETRY_VALIDATION_INVALID_FIELD, EF_INVALID_ARGUMENT);
    }
    if (event.status < EF_OK || static_cast<int>(event.status) > EF_BUSY) {
        return invalid(12, EF_TELEMETRY_VALIDATION_INVALID_FIELD, EF_INVALID_ARGUMENT);
    }
    if (event.reason_code < EF_TELEMETRY_REASON_NONE ||
        event.reason_code > EF_TELEMETRY_REASON_UNKNOWN) {
        return invalid(13, EF_TELEMETRY_VALIDATION_INVALID_FIELD, EF_INVALID_ARGUMENT);
    }
    if (event.resource_provenance < EF_TELEMETRY_PROVENANCE_UNKNOWN ||
        event.resource_provenance > EF_TELEMETRY_PROVENANCE_CONFIGURED) {
        return invalid(19, EF_TELEMETRY_VALIDATION_INVALID_FIELD, EF_INVALID_ARGUMENT);
    }
    if (event.backend_observed < EF_TELEMETRY_BACKEND_UNKNOWN ||
        event.backend_observed > EF_TELEMETRY_BACKEND_NPU) {
        return invalid(20, EF_TELEMETRY_VALIDATION_INVALID_FIELD, EF_INVALID_ARGUMENT);
    }
    if (event.node_state > 4 || event.run_status > 6 || event.admission_outcome > 6) {
        return invalid(14, EF_TELEMETRY_VALIDATION_INVALID_FIELD, EF_INVALID_ARGUMENT);
    }
    if (event.task_class > 3 || event.priority < 0 || event.priority > 31) {
        return invalid(17, EF_TELEMETRY_VALIDATION_INVALID_FIELD, EF_INVALID_ARGUMENT);
    }
    if (event.output_rank > EF_MAX_TENSOR_RANK) {
        return invalid(9, EF_TELEMETRY_VALIDATION_OVER_BOUND, EF_QUOTA);
    }
    if (event.output_dtype < EF_DTYPE_UNKNOWN || event.output_dtype > EF_DTYPE_BOOL) {
        return invalid(10, EF_TELEMETRY_VALIDATION_INVALID_FIELD, EF_INVALID_ARGUMENT);
    }
    if (event.output_rank == 0) {
        for (uint32_t i = 0; i < EF_MAX_TENSOR_RANK; ++i) {
            if (event.output_dims[i] != 0) {
                return invalid(11, EF_TELEMETRY_VALIDATION_INVALID_FIELD, EF_INVALID_ARGUMENT);
            }
        }
    } else {
        if (event.output_dtype == EF_DTYPE_UNKNOWN) {
            return invalid(10, EF_TELEMETRY_VALIDATION_INVALID_FIELD, EF_INVALID_ARGUMENT);
        }
        constexpr uint64_t kMaxDim = 1ull << 30;
        for (uint32_t i = 0; i < EF_MAX_TENSOR_RANK; ++i) {
            if (i < event.output_rank) {
                if (event.output_dims[i] == 0 || event.output_dims[i] > kMaxDim) {
                    return invalid(11, EF_TELEMETRY_VALIDATION_OVER_BOUND, EF_QUOTA);
                }
            } else if (event.output_dims[i] != 0) {
                return invalid(11, EF_TELEMETRY_VALIDATION_INVALID_FIELD, EF_INVALID_ARGUMENT);
            }
        }
    }
    if (!valid_hex64(event.model_digest, sizeof event.model_digest)) {
        return invalid(6, EF_TELEMETRY_VALIDATION_FORBIDDEN_PRIVACY, EF_INVALID_ARGUMENT);
    }
    if (!valid_token(event.runtime_id, sizeof event.runtime_id, true) ||
        !valid_token(event.runtime_build, sizeof event.runtime_build, true)) {
        return invalid(7, EF_TELEMETRY_VALIDATION_FORBIDDEN_PRIVACY, EF_INVALID_ARGUMENT);
    }
    return ValidateOutcome{};
}

TelemetryHub::TelemetryHub(const HubConfig& config, std::function<uint64_t()> clock)
    : config_(config), clock_(std::move(clock)) {
    if (config_.capacity < EF_TELEMETRY_MIN_CAPACITY) config_.capacity = EF_TELEMETRY_MIN_CAPACITY;
    if (config_.capacity > EF_TELEMETRY_MAX_CAPACITY) config_.capacity = EF_TELEMETRY_MAX_CAPACITY;
    if (config_.export_batch_max < 1) config_.export_batch_max = 1;
    if (config_.export_batch_max > EF_TELEMETRY_MAX_EXPORT_BATCH) {
        config_.export_batch_max = EF_TELEMETRY_MAX_EXPORT_BATCH;
    }
    if (config_.sampling_divisor < 1) config_.sampling_divisor = 1;
    if (config_.sampling_divisor > EF_TELEMETRY_MAX_SAMPLING_DIVISOR) {
        config_.sampling_divisor = EF_TELEMETRY_MAX_SAMPLING_DIVISOR;
    }
    enabled_ = config_.enabled != 0;
    if (enabled_) {
        records_.resize(config_.capacity);
    }
}

TelemetryHub::~TelemetryHub() = default;

void TelemetryHub::add_sample(Histogram& hist, uint64_t value) {
    size_t bucket = EF_TELEMETRY_HISTOGRAM_BUCKETS - 1;
    for (size_t i = 0; i < EF_TELEMETRY_HISTOGRAM_BUCKETS; ++i) {
        if (value <= kHistogramUpperNs[i]) {
            bucket = i;
            break;
        }
    }
    if (hist.sample_count == 0) {
        hist.min_ns = value;
        hist.max_ns = value;
    } else {
        hist.min_ns = std::min(hist.min_ns, value);
        hist.max_ns = std::max(hist.max_ns, value);
    }
    hist.sample_count++;
    hist.total_ns += value;
    hist.counts[bucket]++;
}

void TelemetryHub::fill_summary(
    const Histogram& hist,
    uint64_t dropped_total,
    ef_telemetry_latency_summary_t* out) {
    *out = ef_telemetry_latency_summary_t{};
    out->struct_size = sizeof(*out);
    out->struct_version = EF_TELEMETRY_REPORT_VERSION;
    out->sample_count = hist.sample_count;
    out->dropped_sample_count = static_cast<uint32_t>(
        std::min<uint64_t>(dropped_total, std::numeric_limits<uint32_t>::max()));
    out->min_ns = hist.min_ns;
    out->max_ns = hist.max_ns;
    out->total_ns = hist.total_ns;
    out->provenance = EF_TELEMETRY_PROVENANCE_MEASURED;
    out->overflow_count = static_cast<uint32_t>(hist.counts[EF_TELEMETRY_HISTOGRAM_BUCKETS - 1]);
    out->small_sample_warning =
        hist.sample_count < EF_TELEMETRY_MIN_STABLE_SAMPLES ? 1u : 0u;
    for (size_t i = 0; i < EF_TELEMETRY_HISTOGRAM_BUCKETS; ++i) {
        out->bucket_upper_ns[i] = kHistogramUpperNs[i];
        out->bucket_counts[i] = hist.counts[i];
    }
    if (hist.sample_count == 0) {
        out->flags |= 1u; // no samples
    }
    if (dropped_total > 0) {
        out->flags |= 2u; // partial evidence
    }
    if (hist.sample_count >= EF_TELEMETRY_MIN_STABLE_SAMPLES) {
        const uint64_t n = hist.sample_count;
        const uint64_t p50_target = (n + 1) / 2;
        const uint64_t p95_target = (n * 95 + 99) / 100;
        uint64_t cumulative = 0;
        bool p50_set = false;
        bool p95_set = false;
        for (size_t i = 0; i < EF_TELEMETRY_HISTOGRAM_BUCKETS; ++i) {
            cumulative += hist.counts[i];
            if (!p50_set && cumulative >= p50_target) {
                out->p50_upper_ns = kHistogramUpperNs[i];
                p50_set = true;
            }
            if (!p95_set && cumulative >= p95_target) {
                out->p95_upper_ns = kHistogramUpperNs[i];
                p95_set = true;
            }
        }
        if (!p50_set) out->p50_upper_ns = std::numeric_limits<uint64_t>::max();
        if (!p95_set) out->p95_upper_ns = std::numeric_limits<uint64_t>::max();
    }
}

bool TelemetryHub::should_sample_locked(const ef_telemetry_event_t& event) {
    if (config_.sampling_divisor <= 1) return false;
    if (event.event_code != EF_TELEMETRY_EVENT_NODE_START) return false;
    sampling_counter_++;
    return (sampling_counter_ % config_.sampling_divisor) != 0;
}

void TelemetryHub::update_metrics_locked(const ef_telemetry_event_t& event) {
    metrics_.events_accepted++;
    if (event.event_code >= EF_TELEMETRY_EVENT_RUN_START &&
        event.event_code <= EF_TELEMETRY_EVENT_EXPORT_STATUS) {
        metrics_.event_counts[event.event_code - 1]++;
    }
    metrics_.last_event_code = static_cast<uint64_t>(event.event_code);
    if (event.run_id != 0) metrics_.last_run_id = event.run_id;
    if (event.trace_id != 0) metrics_.last_trace_id = event.trace_id;
    metrics_.last_status = event.status;
    metrics_.last_reason = static_cast<uint32_t>(event.reason_code);
    if (event.backend_observed == EF_TELEMETRY_BACKEND_UNKNOWN) {
        metrics_.backend_unknown++;
    } else {
        metrics_.backend_known++;
        metrics_.last_backend = static_cast<uint32_t>(event.backend_observed);
    }
    if (event.resource_estimate_bytes > 0) {
        metrics_.resource_total += event.resource_estimate_bytes;
        metrics_.memory_provenance = static_cast<uint32_t>(event.resource_provenance);
    }
    switch (event.event_code) {
        case EF_TELEMETRY_EVENT_RUN_START:
            metrics_.runs_started++;
            break;
        case EF_TELEMETRY_EVENT_RUN_END:
            if (event.run_status == 1) metrics_.runs_completed++;
            else if (event.run_status == 2) metrics_.runs_partial++;
            else if (event.run_status == 3) metrics_.runs_failed++;
            else if (event.run_status == 4) metrics_.runs_cancelled++;
            else if (event.run_status == 5) metrics_.runs_failed++;
            else if (event.run_status == 6) metrics_.runs_skipped++;
            add_sample(metrics_.pipeline_latency, event.duration_ns);
            if (event.status != EF_OK || event.run_status != 1) {
                metrics_.last_failure_reason = static_cast<uint32_t>(event.reason_code);
            }
            break;
        case EF_TELEMETRY_EVENT_NODE_START:
            metrics_.nodes_started++;
            break;
        case EF_TELEMETRY_EVENT_NODE_END:
            if (event.node_state == 1) metrics_.nodes_succeeded++;
            else if (event.node_state == 2) metrics_.nodes_failed++;
            else if (event.node_state == 3) metrics_.nodes_cancelled++;
            else if (event.node_state == 4) metrics_.nodes_skipped++;
            if (event.node_state == 2 || event.node_state == 3 || event.node_state == 4) {
                metrics_.last_failure_reason = static_cast<uint32_t>(event.reason_code);
            }
            break;
        case EF_TELEMETRY_EVENT_ADMISSION_DECISION:
            metrics_.admission_total++;
            if (event.admission_outcome == 1) metrics_.admission_admit++;
            else if (event.admission_outcome == 2) metrics_.admission_queue++;
            else if (event.admission_outcome == 5) metrics_.admission_reject++;
            metrics_.last_admission_outcome = event.admission_outcome;
            metrics_.last_admission_reason = static_cast<uint32_t>(event.reason_code);
            if (event.admission_outcome == 5) {
                metrics_.last_failure_reason = static_cast<uint32_t>(event.reason_code);
            }
            break;
        case EF_TELEMETRY_EVENT_TASK_STARTED:
            metrics_.tasks_started++;
            break;
        case EF_TELEMETRY_EVENT_TASK_COMPLETE:
            if (event.status == EF_OK) metrics_.tasks_completed++;
            else metrics_.tasks_failed++;
            add_sample(metrics_.queue_wait, event.queue_wait_ns);
            break;
        case EF_TELEMETRY_EVENT_TASK_CANCELLED:
            metrics_.tasks_cancelled++;
            break;
        case EF_TELEMETRY_EVENT_SESSION_OPEN:
            metrics_.session_opens++;
            add_sample(metrics_.session_load, event.load_ns);
            break;
        case EF_TELEMETRY_EVENT_SESSION_EXECUTED:
            metrics_.session_executions++;
            if ((event.flags & EF_TELEMETRY_EVENT_FLAG_COLD) != 0) {
                add_sample(metrics_.service_cold, event.service_ns);
            } else {
                add_sample(metrics_.service_warm, event.service_ns);
            }
            break;
        case EF_TELEMETRY_EVENT_SESSION_EVICTED:
            metrics_.session_evictions++;
            metrics_.last_failure_reason = static_cast<uint32_t>(event.reason_code);
            break;
        case EF_TELEMETRY_EVENT_SESSION_CLOSED:
            metrics_.session_closures++;
            break;
        case EF_TELEMETRY_EVENT_SESSION_QUARANTINED:
            metrics_.session_quarantines++;
            metrics_.last_failure_reason = static_cast<uint32_t>(event.reason_code);
            break;
        case EF_TELEMETRY_EVENT_ERROR:
        case EF_TELEMETRY_EVENT_RESOURCE_PRESSURE:
            metrics_.last_failure_reason = static_cast<uint32_t>(event.reason_code);
            break;
        default:
            break;
    }
}

ef_status_t TelemetryHub::record(
    const ef_telemetry_event_t& event, ValidateOutcome* out_validation) {
    if (!enabled_) {
        if (out_validation) *out_validation = ValidateOutcome{};
        return EF_OK;
    }
    const ValidateOutcome validation = validate_event(event);
    std::lock_guard<std::mutex> lock(mutex_);
    metrics_.events_seen++;
    if (validation.status != EF_OK) {
        metrics_.dropped_invalid++;
        if (out_validation) *out_validation = validation;
        return validation.status;
    }
    if (should_sample_locked(event)) {
        metrics_.dropped_sampled++;
        if (out_validation) *out_validation = ValidateOutcome{};
        return EF_OK;
    }
    Record record;
    record.sequence = next_sequence_++;
    record.event = event;
    if (count_ < records_.size()) {
        records_[(head_ + count_) % records_.size()] = record;
        count_++;
    } else {
        // Bounded ring: overwrite/drop the oldest event, count the loss.
        records_[head_] = record;
        head_ = (head_ + 1) % records_.size();
        metrics_.dropped_overflow++;
    }
    update_metrics_locked(event);
    if (out_validation) *out_validation = ValidateOutcome{};
    return EF_OK;
}

ef_status_t TelemetryHub::snapshot(
    const ef_telemetry_query_t& query,
    ef_telemetry_event_t* out_records,
    uint32_t capacity,
    ef_telemetry_snapshot_info_t* out_info) {
    std::lock_guard<std::mutex> lock(mutex_);
    *out_info = ef_telemetry_snapshot_info_t{};
    out_info->struct_size = sizeof(*out_info);
    out_info->struct_version = EF_TELEMETRY_SNAPSHOT_INFO_VERSION;
    out_info->capacity = config_.capacity;
    out_info->stored = static_cast<uint32_t>(count_);
    out_info->events_seen = static_cast<uint32_t>(metrics_.events_seen);
    out_info->events_accepted = static_cast<uint32_t>(metrics_.events_accepted);
    out_info->dropped_invalid = static_cast<uint32_t>(metrics_.dropped_invalid);
    out_info->dropped_overflow = static_cast<uint32_t>(metrics_.dropped_overflow);
    out_info->dropped_sampled = static_cast<uint32_t>(metrics_.dropped_sampled);
    const uint64_t total_drops =
        metrics_.dropped_invalid + metrics_.dropped_overflow + metrics_.dropped_sampled;
    out_info->partial_evidence = total_drops > 0 ? 1u : 0u;
    bool saw_run_start = query.run_id == 0;
    bool saw_run_end = query.run_id == 0;
    uint32_t matched = 0;
    for (size_t i = 0; i < count_; ++i) {
        const Record& record = records_[(head_ + i) % records_.size()];
        const ef_telemetry_event_t& event = record.event;
        if (query.run_id != 0 && event.run_id != query.run_id) continue;
        if (query.trace_id != 0 && event.trace_id != query.trace_id) continue;
        if (query.event_code != 0 && event.event_code != query.event_code) continue;
        if (query.run_id != 0) {
            if (event.event_code == EF_TELEMETRY_EVENT_RUN_START) saw_run_start = true;
            if (event.event_code == EF_TELEMETRY_EVENT_RUN_END) saw_run_end = true;
        }
        if (out_records != nullptr && matched < capacity) {
            out_records[matched] = event;
            out_records[matched].struct_size = sizeof(ef_telemetry_event_t);
            out_records[matched].struct_version = EF_TELEMETRY_EVENT_VERSION;
        }
        matched++;
    }
    out_info->total_matched = matched;
    out_info->returned = out_records == nullptr ? 0 : std::min(matched, capacity);
    out_info->incomplete =
        (!saw_run_start || !saw_run_end || out_info->partial_evidence != 0) ? 1u : 0u;
    return EF_OK;
}

ef_status_t TelemetryHub::report(ef_telemetry_report_t* out_report) {
    std::lock_guard<std::mutex> lock(mutex_);
    *out_report = ef_telemetry_report_t{};
    out_report->struct_size = sizeof(*out_report);
    out_report->struct_version = EF_TELEMETRY_REPORT_VERSION;
    out_report->schema_version = EF_TELEMETRY_SCHEMA_VERSION;
    out_report->policy_version = EF_TELEMETRY_POLICY_VERSION;
    out_report->config_version = EF_TELEMETRY_CONFIG_VERSION;
    out_report->enabled = enabled_ ? 1u : 0u;
    out_report->export_enabled = config_.export_enabled ? 1u : 0u;
    for (size_t i = 0; i < EF_TELEMETRY_EVENT_CODE_COUNT; ++i) {
        out_report->event_counts[i] = metrics_.event_counts[i];
    }
    out_report->records_capacity = config_.capacity;
    out_report->records_stored = static_cast<uint32_t>(count_);
    out_report->events_seen = static_cast<uint32_t>(metrics_.events_seen);
    out_report->events_accepted = static_cast<uint32_t>(metrics_.events_accepted);
    out_report->events_dropped_invalid = static_cast<uint32_t>(metrics_.dropped_invalid);
    out_report->events_dropped_overflow = static_cast<uint32_t>(metrics_.dropped_overflow);
    out_report->events_dropped_sampled = static_cast<uint32_t>(metrics_.dropped_sampled);
    out_report->export_rejected_invalid =
        static_cast<uint32_t>(metrics_.export_rejected_invalid);
    out_report->export_batches = static_cast<uint32_t>(metrics_.export_batches);
    out_report->export_records = static_cast<uint32_t>(metrics_.export_records);
    out_report->export_rate_limited_count =
        static_cast<uint32_t>(metrics_.export_rate_limited);
    out_report->export_missed_records = static_cast<uint32_t>(metrics_.export_missed);
    out_report->export_bytes = metrics_.export_bytes;
    out_report->runs_started = static_cast<uint32_t>(metrics_.runs_started);
    out_report->runs_completed = static_cast<uint32_t>(metrics_.runs_completed);
    out_report->runs_partial = static_cast<uint32_t>(metrics_.runs_partial);
    out_report->runs_failed = static_cast<uint32_t>(metrics_.runs_failed);
    out_report->runs_cancelled = static_cast<uint32_t>(metrics_.runs_cancelled);
    out_report->runs_skipped = static_cast<uint32_t>(metrics_.runs_skipped);
    out_report->nodes_started = static_cast<uint32_t>(metrics_.nodes_started);
    out_report->nodes_succeeded = static_cast<uint32_t>(metrics_.nodes_succeeded);
    out_report->nodes_failed = static_cast<uint32_t>(metrics_.nodes_failed);
    out_report->nodes_cancelled = static_cast<uint32_t>(metrics_.nodes_cancelled);
    out_report->nodes_skipped = static_cast<uint32_t>(metrics_.nodes_skipped);
    out_report->admission_total = static_cast<uint32_t>(metrics_.admission_total);
    out_report->admission_admit = static_cast<uint32_t>(metrics_.admission_admit);
    out_report->admission_queue = static_cast<uint32_t>(metrics_.admission_queue);
    out_report->admission_reject = static_cast<uint32_t>(metrics_.admission_reject);
    out_report->tasks_started = static_cast<uint32_t>(metrics_.tasks_started);
    out_report->tasks_completed = static_cast<uint32_t>(metrics_.tasks_completed);
    out_report->tasks_failed = static_cast<uint32_t>(metrics_.tasks_failed);
    out_report->tasks_cancelled = static_cast<uint32_t>(metrics_.tasks_cancelled);
    out_report->session_opens = static_cast<uint32_t>(metrics_.session_opens);
    out_report->session_executions = static_cast<uint32_t>(metrics_.session_executions);
    out_report->session_evictions = static_cast<uint32_t>(metrics_.session_evictions);
    out_report->session_closures = static_cast<uint32_t>(metrics_.session_closures);
    out_report->session_quarantines = static_cast<uint32_t>(metrics_.session_quarantines);
    out_report->backend_observed_unknown = static_cast<uint32_t>(metrics_.backend_unknown);
    out_report->backend_observed_known = static_cast<uint32_t>(metrics_.backend_known);
    out_report->last_backend_observed = metrics_.last_backend;
    out_report->memory_provenance = metrics_.memory_provenance;
    out_report->last_admission_outcome = metrics_.last_admission_outcome;
    out_report->last_admission_reason = metrics_.last_admission_reason;
    out_report->last_failure_reason = metrics_.last_failure_reason;
    out_report->last_reason_code = metrics_.last_reason;
    out_report->last_status = metrics_.last_status;
    out_report->resource_estimate_total_bytes = metrics_.resource_total;
    const uint64_t dropped_total =
        metrics_.dropped_invalid + metrics_.dropped_overflow + metrics_.dropped_sampled;
    fill_summary(metrics_.queue_wait, dropped_total, &out_report->queue_wait);
    fill_summary(metrics_.service_cold, dropped_total, &out_report->service_cold);
    fill_summary(metrics_.service_warm, dropped_total, &out_report->service_warm);
    fill_summary(metrics_.session_load, dropped_total, &out_report->session_load);
    fill_summary(metrics_.pipeline_latency, dropped_total, &out_report->pipeline_latency);
    if (dropped_total > 0) out_report->flags |= 1u;
    if (out_report->queue_wait.small_sample_warning ||
        out_report->service_cold.small_sample_warning ||
        out_report->service_warm.small_sample_warning ||
        out_report->session_load.small_sample_warning ||
        out_report->pipeline_latency.small_sample_warning) {
        out_report->flags |= 2u;
    }
    return EF_OK;
}

ef_status_t TelemetryHub::inspect(ef_telemetry_inspector_t* out_inspector) {
    ef_telemetry_report_t report_value;
    report(&report_value);
    *out_inspector = ef_telemetry_inspector_t{};
    out_inspector->struct_size = sizeof(*out_inspector);
    out_inspector->struct_version = EF_TELEMETRY_INSPECTOR_VERSION;
    out_inspector->schema_version = EF_TELEMETRY_SCHEMA_VERSION;
    out_inspector->policy_version = EF_TELEMETRY_POLICY_VERSION;
    out_inspector->config_version = EF_TELEMETRY_CONFIG_VERSION;
    out_inspector->enabled = report_value.enabled;
    out_inspector->export_enabled = report_value.export_enabled;
    out_inspector->capacity = report_value.records_capacity;
    out_inspector->stored = report_value.records_stored;
    out_inspector->events_seen = report_value.events_seen;
    out_inspector->events_accepted = report_value.events_accepted;
    out_inspector->dropped_invalid = report_value.events_dropped_invalid;
    out_inspector->dropped_overflow = report_value.events_dropped_overflow;
    out_inspector->dropped_sampled = report_value.events_dropped_sampled;
    out_inspector->partial_evidence =
        (report_value.events_dropped_invalid + report_value.events_dropped_overflow +
         report_value.events_dropped_sampled) > 0
            ? 1u
            : 0u;
    out_inspector->latest_event_code = static_cast<uint32_t>(metrics_.last_event_code);
    out_inspector->latest_run_id = metrics_.last_run_id;
    out_inspector->latest_trace_id = metrics_.last_trace_id;
    out_inspector->last_admission_outcome = report_value.last_admission_outcome;
    out_inspector->last_admission_reason = report_value.last_admission_reason;
    out_inspector->last_failure_reason = report_value.last_failure_reason;
    out_inspector->last_reason_code = report_value.last_reason_code;
    out_inspector->last_status = report_value.last_status;
    out_inspector->last_backend_observed = report_value.last_backend_observed;
    out_inspector->backend_observed_unknown = report_value.backend_observed_unknown;
    out_inspector->backend_observed_known = report_value.backend_observed_known;
    out_inspector->memory_provenance = report_value.memory_provenance;
    out_inspector->resource_estimate_total_bytes = report_value.resource_estimate_total_bytes;
    out_inspector->runs_completed = report_value.runs_completed;
    out_inspector->runs_partial = report_value.runs_partial;
    out_inspector->runs_failed = report_value.runs_failed;
    out_inspector->runs_cancelled = report_value.runs_cancelled;
    out_inspector->runs_skipped = report_value.runs_skipped;
    out_inspector->nodes_succeeded = report_value.nodes_succeeded;
    out_inspector->nodes_failed = report_value.nodes_failed;
    out_inspector->nodes_cancelled = report_value.nodes_cancelled;
    out_inspector->nodes_skipped = report_value.nodes_skipped;
    out_inspector->session_evictions = report_value.session_evictions;
    out_inspector->session_quarantines = report_value.session_quarantines;
    out_inspector->export_records = report_value.export_records;
    out_inspector->export_rate_limited_count = report_value.export_rate_limited_count;
    out_inspector->export_rejected_invalid = report_value.export_rejected_invalid;
    if (out_inspector->partial_evidence) out_inspector->flags |= 1u;
    if (out_inspector->export_rejected_invalid > 0) out_inspector->flags |= 2u;
    return EF_OK;
}

ef_status_t TelemetryHub::inspect_run(
    uint64_t run_id, ef_telemetry_run_inspection_t* out_inspection) {
    std::lock_guard<std::mutex> lock(mutex_);
    *out_inspection = ef_telemetry_run_inspection_t{};
    out_inspection->struct_size = sizeof(*out_inspection);
    out_inspection->struct_version = EF_TELEMETRY_RUN_INSPECTION_VERSION;
    out_inspection->run_id = run_id;
    bool saw_run_start = false;
    bool saw_run_end = false;
    for (size_t i = 0; i < count_; ++i) {
        const Record& record = records_[(head_ + i) % records_.size()];
        const ef_telemetry_event_t& event = record.event;
        if (event.run_id != run_id) continue;
        out_inspection->record_count++;
        if (out_inspection->trace_id == 0 && event.trace_id != 0) {
            out_inspection->trace_id = event.trace_id;
        }
        switch (event.event_code) {
            case EF_TELEMETRY_EVENT_RUN_START:
                saw_run_start = true;
                out_inspection->run_started = 1;
                break;
            case EF_TELEMETRY_EVENT_RUN_END:
                saw_run_end = true;
                out_inspection->run_finished = 1;
                out_inspection->terminal_run_status = event.run_status;
                out_inspection->terminal_status = event.status;
                out_inspection->reason_code = static_cast<uint32_t>(event.reason_code);
                out_inspection->pipeline_duration_ns = event.duration_ns;
                break;
            case EF_TELEMETRY_EVENT_NODE_START:
                out_inspection->node_started_count++;
                break;
            case EF_TELEMETRY_EVENT_NODE_END:
                out_inspection->node_finished_count++;
                if (event.node_state == 1) out_inspection->nodes_succeeded++;
                else if (event.node_state == 2) out_inspection->nodes_failed++;
                else if (event.node_state == 3) out_inspection->nodes_cancelled++;
                else if (event.node_state == 4) out_inspection->nodes_skipped++;
                break;
            case EF_TELEMETRY_EVENT_ADMISSION_DECISION:
            case EF_TELEMETRY_EVENT_TASK_STARTED:
            case EF_TELEMETRY_EVENT_TASK_COMPLETE:
            case EF_TELEMETRY_EVENT_TASK_CANCELLED:
                out_inspection->task_events++;
                break;
            case EF_TELEMETRY_EVENT_SESSION_OPEN:
            case EF_TELEMETRY_EVENT_SESSION_EXECUTED:
            case EF_TELEMETRY_EVENT_SESSION_EVICTED:
            case EF_TELEMETRY_EVENT_SESSION_CLOSED:
            case EF_TELEMETRY_EVENT_SESSION_QUARANTINED:
                out_inspection->session_events++;
                break;
            default:
                break;
        }
    }
    const uint64_t total_drops =
        metrics_.dropped_invalid + metrics_.dropped_overflow + metrics_.dropped_sampled;
    out_inspection->partial_evidence = total_drops > 0 ? 1u : 0u;
    out_inspection->incomplete = (!saw_run_start || !saw_run_end) ? 1u : 0u;
    if (out_inspection->partial_evidence) out_inspection->incomplete = 1u;
    return EF_OK;
}

bool TelemetryHub::format_record(const Record& record, std::string* out) const {
    const ef_telemetry_event_t& e = record.event;
    std::ostringstream line;
    line << "schema=" << EF_TELEMETRY_SCHEMA_VERSION << " seq=" << record.sequence
         << " ev=" << e.event_code << " flags=" << e.flags
         << " ts=" << e.timestamp_monotonic_ns << " wall=" << e.wall_clock_unix_ns
         << " trace=" << e.trace_id << " span=" << e.span_id << " parent=" << e.parent_span_id
         << " run=" << e.run_id << " node=" << e.node_id << " task=" << e.task_id
         << " session=" << e.session_id << " class=" << e.task_class << " prio=" << e.priority
         << " status=" << static_cast<int>(e.status) << " reason=" << e.reason_code
         << " state=" << e.node_state << " run_status=" << e.run_status
         << " outcome=" << e.admission_outcome << " qw=" << e.queue_wait_ns
         << " svc=" << e.service_ns << " dur=" << e.duration_ns << " load=" << e.load_ns
         << " res=" << e.resource_estimate_bytes << " prov=" << e.resource_provenance
         << " backend=" << e.backend_observed
         << " dtype=" << static_cast<int>(e.output_dtype) << " rank=" << e.output_rank
         << " dims=" << number_or_zero(e.output_dims, e.output_rank)
         << " model=" << e.model_digest << " runtime=" << e.runtime_id
         << " build=" << e.runtime_build << '\n';
    *out = line.str();
    return true;
}

ef_status_t TelemetryHub::export_pull(
    char* out_buffer, size_t capacity, ef_telemetry_export_result_t* out_result) {
    *out_result = ef_telemetry_export_result_t{};
    out_result->struct_size = sizeof(*out_result);
    out_result->struct_version = EF_TELEMETRY_EXPORT_RESULT_VERSION;
    if (!enabled_ || !config_.export_enabled) return EF_NOT_SUPPORTED;
    if (out_buffer == nullptr || capacity == 0) return EF_INVALID_ARGUMENT;
    const uint64_t now = clock_ ? clock_() : monotonic_now_ns();
    std::lock_guard<std::mutex> lock(mutex_);
    if (config_.export_min_interval_ns > 0 && last_export_ns_ > 0 &&
        now - last_export_ns_ < config_.export_min_interval_ns) {
        metrics_.export_rate_limited++;
        out_result->rate_limited = 1;
        out_result->next_sequence = export_cursor_ + 1;
        const auto expired = std::to_string(EF_TELEMETRY_REASON_EXPORT_REJECTED);
        (void)expired;
        return EF_BUSY;
    }
    if (count_ == 0) {
        out_result->next_sequence = export_cursor_ + 1;
        return EF_OK;
    }
    const uint64_t oldest_sequence = records_[head_].sequence;
    if (oldest_sequence > export_cursor_ + 1) {
        metrics_.export_missed += oldest_sequence - export_cursor_ - 1;
    }
    size_t written = 0;
    uint32_t exported = 0;
    uint32_t skipped_invalid = 0;
    uint64_t cursor = export_cursor_;
    bool stopped_for_space = false;
    for (size_t i = 0; i < count_ && exported < config_.export_batch_max; ++i) {
        const Record& record = records_[(head_ + i) % records_.size()];
        if (record.sequence <= export_cursor_) continue;
        // Revalidate schema/privacy allowlist at export boundary.
        if (validate_event(record.event).status != EF_OK) {
            skipped_invalid++;
            metrics_.export_rejected_invalid++;
            cursor = record.sequence;
            continue;
        }
        std::string line;
        format_record(record, &line);
        if (line.size() > capacity - 1 - written) {
            stopped_for_space = true;
            break;
        }
        std::memcpy(out_buffer + written, line.data(), line.size());
        written += line.size();
        exported++;
        cursor = record.sequence;
    }
    if (written < capacity) out_buffer[written] = '\0';
    if (stopped_for_space && exported == 0 && skipped_invalid == 0) {
        out_result->bytes_written = 0;
        out_result->next_sequence = export_cursor_ + 1;
        return EF_QUOTA;
    }
    out_result->records_exported = exported;
    out_result->bytes_written = static_cast<uint32_t>(written);
    out_result->records_skipped_invalid = skipped_invalid;
    out_result->rate_limited = 0;
    if (exported > 0) {
        export_cursor_ = cursor;
        last_export_ns_ = now;
        metrics_.export_batches++;
        metrics_.export_records += exported;
        metrics_.export_bytes += written;
    } else if (cursor > export_cursor_) {
        export_cursor_ = cursor;
    }
    uint32_t remaining = 0;
    for (size_t i = 0; i < count_; ++i) {
        const Record& record = records_[(head_ + i) % records_.size()];
        if (record.sequence > export_cursor_) remaining++;
    }
    out_result->remaining_estimate = remaining;
    out_result->next_sequence = export_cursor_ + 1;
    return EF_OK;
}

// ---------- Global hooks ----------

namespace {
std::mutex g_active_mutex;
std::shared_ptr<TelemetryHub> g_active_hub;
std::atomic<bool> g_enabled{false};
std::atomic<uint64_t> g_span_counter{1};
std::atomic<uint64_t> g_object_counter{1};
thread_local CorrelationContext g_context;
}  // namespace

void set_active_hub(const std::shared_ptr<TelemetryHub>& hub) {
    std::lock_guard<std::mutex> lock(g_active_mutex);
    g_active_hub = hub;
    g_enabled.store(hub != nullptr && hub->enabled(), std::memory_order_release);
}

void clear_active_hub(const TelemetryHub* hub) {
    std::lock_guard<std::mutex> lock(g_active_mutex);
    if (g_active_hub && g_active_hub.get() == hub) {
        g_enabled.store(false, std::memory_order_release);
        g_active_hub.reset();
    }
}

bool enabled() { return g_enabled.load(std::memory_order_relaxed); }

void record_event(const ef_telemetry_event_t& event) {
    if (!g_enabled.load(std::memory_order_relaxed)) return;
    std::shared_ptr<TelemetryHub> hub;
    {
        std::lock_guard<std::mutex> lock(g_active_mutex);
        hub = g_active_hub;
    }
    if (!hub) return;
    (void)hub->record(event, nullptr);
}

uint64_t next_span_id() { return g_span_counter.fetch_add(1, std::memory_order_relaxed); }
uint64_t next_object_id() { return g_object_counter.fetch_add(1, std::memory_order_relaxed); }

void set_current_context(const CorrelationContext& context) { g_context = context; }
CorrelationContext current_context() { return g_context; }
void clear_current_context() { g_context = CorrelationContext{}; }

ef_telemetry_event_t make_base_event(
    ef_telemetry_event_code_t code, const CorrelationContext& ctx) {
    ef_telemetry_event_t event{};
    event.struct_size = sizeof(event);
    event.struct_version = EF_TELEMETRY_EVENT_VERSION;
    event.event_code = code;
    event.timestamp_monotonic_ns = monotonic_now_ns();
    event.wall_clock_unix_ns = wall_now_unix();
    event.run_id = ctx.run_id;
    event.trace_id = ctx.trace_id;
    event.parent_span_id = ctx.parent_span_id;
    event.node_id = ctx.node_id;
    event.backend_observed = EF_TELEMETRY_BACKEND_UNKNOWN;
    event.resource_provenance = EF_TELEMETRY_PROVENANCE_UNKNOWN;
    return event;
}

void finalize_timestamps(
    ef_telemetry_event_t* event, uint64_t monotonic_ns, uint64_t wall_unix_ns) {
    if (!event) return;
    event->timestamp_monotonic_ns = monotonic_ns;
    event->wall_clock_unix_ns = wall_unix_ns;
}

void copy_token(char* destination, size_t capacity, const std::string& source) {
    if (!destination || capacity == 0) return;
    const size_t length = std::min(source.size(), capacity - 1);
    std::memcpy(destination, source.data(), length);
    destination[length] = '\0';
}

}  // namespace edgeflow::telemetry
