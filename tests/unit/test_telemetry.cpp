// M7 host/core unit tests — closed telemetry schema/privacy validation,
// bounded ring/loss accounting, sampling, metrics/histograms/provenance,
// correlated M4/M5/M6 lifecycle traces, inspector/run reconstruction, export
// rate/batch/filtering, disabled early-return and paired overhead measurement.
#include "pipeline/pipeline_internal.h"
#include "scheduler/scheduler.h"
#include "telemetry/telemetry_internal.h"

#include "buffer/buffer.h"
#include "model/sha256.h"
#include "resource/accounting.h"
#include "resource/budget.h"
#include "resource/eviction.h"
#include "resource/governor.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using edgeflow::Buffer;
using edgeflow::TensorSpec;
using namespace edgeflow::telemetry;

#define CHECK(condition)                                                                     \
    do {                                                                                     \
        if (!(condition)) {                                                                  \
            std::fprintf(stderr, "CHECK FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            return 1;                                                                        \
        }                                                                                    \
    } while (0)

namespace {

uint64_t now_ns() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

ef_telemetry_event_t base_event(ef_telemetry_event_code_t code) {
    ef_telemetry_event_t event{};
    event.struct_size = sizeof(event);
    event.struct_version = EF_TELEMETRY_EVENT_VERSION;
    event.event_code = code;
    event.timestamp_monotonic_ns = 100;
    event.wall_clock_unix_ns = 1700000000;
    event.status = EF_OK;
    event.reason_code = EF_TELEMETRY_REASON_NONE;
    event.resource_provenance = EF_TELEMETRY_PROVENANCE_UNKNOWN;
    event.backend_observed = EF_TELEMETRY_BACKEND_UNKNOWN;
    return event;
}

std::string make_hex(char c) { return std::string(64, c); }

int test_schema_privacy_validation_and_disabled() {
    ef_telemetry_event_t valid = base_event(EF_TELEMETRY_EVENT_SESSION_EXECUTED);
    valid.model_digest[0] = '\0';
    copy_token(valid.model_digest, sizeof valid.model_digest, make_hex('a'));
    copy_token(valid.runtime_id, sizeof valid.runtime_id, "executorch");
    copy_token(valid.runtime_build, sizeof valid.runtime_build, "debug+985c");
    valid.output_dtype = EF_DTYPE_FLOAT32;
    valid.output_rank = 2;
    valid.output_dims[0] = 1;
    valid.output_dims[1] = 10;
    valid.service_ns = 123;
    CHECK(validate_event(valid).status == EF_OK);

    auto expect_code = [&](const ef_telemetry_event_t& event,
                           ef_telemetry_validation_code_t code) {
        const ValidateOutcome outcome = validate_event(event);
        return outcome.code == code && outcome.status != EF_OK;
    };
    ef_telemetry_event_t bad = valid;
    bad.struct_version = 2;
    CHECK(validate_event(bad).code == EF_TELEMETRY_VALIDATION_UNSUPPORTED_SCHEMA &&
          validate_event(bad).status == EF_NOT_SUPPORTED);
    bad = valid;
    bad.struct_size = 8;
    CHECK(expect_code(bad, EF_TELEMETRY_VALIDATION_INVALID_FIELD));
    bad = valid;
    bad.event_code = 99;
    CHECK(expect_code(bad, EF_TELEMETRY_VALIDATION_INVALID_FIELD));
    bad = valid;
    bad.flags = 0x80;
    CHECK(expect_code(bad, EF_TELEMETRY_VALIDATION_INVALID_FIELD));
    bad = valid;
    bad.reserved0 = 1;
    CHECK(expect_code(bad, EF_TELEMETRY_VALIDATION_INVALID_FIELD));
    bad = valid;
    bad.status = static_cast<ef_status_t>(99);
    CHECK(expect_code(bad, EF_TELEMETRY_VALIDATION_INVALID_FIELD));
    bad = valid;
    bad.reason_code = 99;
    CHECK(expect_code(bad, EF_TELEMETRY_VALIDATION_INVALID_FIELD));
    bad = valid;
    bad.resource_provenance = static_cast<ef_telemetry_provenance_t>(9);
    CHECK(expect_code(bad, EF_TELEMETRY_VALIDATION_INVALID_FIELD));
    bad = valid;
    bad.backend_observed = static_cast<ef_telemetry_backend_t>(9);
    CHECK(expect_code(bad, EF_TELEMETRY_VALIDATION_INVALID_FIELD));
    bad = valid;
    bad.task_class = 9;
    CHECK(expect_code(bad, EF_TELEMETRY_VALIDATION_INVALID_FIELD));
    bad = valid;
    bad.priority = 32;
    CHECK(expect_code(bad, EF_TELEMETRY_VALIDATION_INVALID_FIELD));
    bad = valid;
    bad.output_rank = EF_MAX_TENSOR_RANK + 1;
    CHECK(expect_code(bad, EF_TELEMETRY_VALIDATION_OVER_BOUND));
    bad = valid;
    bad.output_dims[1] = 0;
    CHECK(expect_code(bad, EF_TELEMETRY_VALIDATION_OVER_BOUND));
    bad = valid;
    bad.output_dims[1] = (1ull << 31);
    CHECK(expect_code(bad, EF_TELEMETRY_VALIDATION_OVER_BOUND));
    bad = valid;
    bad.output_rank = 0;
    bad.output_dims[0] = 1;
    CHECK(expect_code(bad, EF_TELEMETRY_VALIDATION_INVALID_FIELD));
    bad = valid;
    bad.output_dtype = static_cast<ef_dtype_t>(99);
    CHECK(expect_code(bad, EF_TELEMETRY_VALIDATION_INVALID_FIELD));

    // Privacy probes: forbidden strings/paths/user identifiers/non-hex.
    bad = valid;
    bad.model_digest[0] = 'G';
    CHECK(expect_code(bad, EF_TELEMETRY_VALIDATION_FORBIDDEN_PRIVACY));
    bad = valid;
    std::memset(bad.model_digest, 'z', 64);
    bad.model_digest[64] = '\0';
    CHECK(expect_code(bad, EF_TELEMETRY_VALIDATION_FORBIDDEN_PRIVACY));
    bad = valid;
    copy_token(bad.runtime_id, sizeof bad.runtime_id, "/tmp/models/x.pte");
    CHECK(expect_code(bad, EF_TELEMETRY_VALIDATION_FORBIDDEN_PRIVACY));
    bad = valid;
    copy_token(bad.runtime_id, sizeof bad.runtime_id, "user@example.com");
    CHECK(expect_code(bad, EF_TELEMETRY_VALIDATION_FORBIDDEN_PRIVACY));
    bad = valid;
    copy_token(bad.runtime_id, sizeof bad.runtime_id, "prompt hello");
    CHECK(expect_code(bad, EF_TELEMETRY_VALIDATION_FORBIDDEN_PRIVACY));
    bad = valid;
    copy_token(bad.runtime_id, sizeof bad.runtime_id, "line\nbreak");
    CHECK(expect_code(bad, EF_TELEMETRY_VALIDATION_FORBIDDEN_PRIVACY));
    bad = valid;
    copy_token(bad.runtime_build, sizeof bad.runtime_build, "../secret");
    CHECK(expect_code(bad, EF_TELEMETRY_VALIDATION_FORBIDDEN_PRIVACY));
    bad = valid;
    std::memset(bad.runtime_id, 'a', sizeof bad.runtime_id); // not NUL terminated
    CHECK(expect_code(bad, EF_TELEMETRY_VALIDATION_FORBIDDEN_PRIVACY));
    bad = valid;
    bad.model_digest[0] = '\0';
    bad.runtime_id[0] = '\0';
    bad.runtime_build[0] = '\0';
    CHECK(validate_event(bad).status == EF_OK);

    // Disabled: valid handle semantics, early return before validation/storage.
    HubConfig disabled_config;
    disabled_config.enabled = false;
    disabled_config.export_enabled = true; // export still unavailable when disabled
    auto disabled_hub = std::make_shared<TelemetryHub>(disabled_config);
    ef_telemetry_event_t invalid = base_event(EF_TELEMETRY_EVENT_RUN_START);
    invalid.struct_version = 99;
    CHECK(disabled_hub->record(invalid) == EF_OK); // early return, no validation
    ef_telemetry_report_t disabled_report;
    CHECK(disabled_hub->report(&disabled_report) == EF_OK);
    CHECK(disabled_report.enabled == 0);
    CHECK(disabled_report.events_seen == 0);
    CHECK(disabled_report.events_accepted == 0);
    CHECK(disabled_report.events_dropped_invalid == 0);
    CHECK(disabled_report.records_stored == 0);
    CHECK(disabled_report.records_capacity == disabled_config.capacity);
    CHECK(disabled_report.queue_wait.sample_count == 0);
    CHECK(disabled_report.queue_wait.small_sample_warning == 1);
    CHECK(disabled_report.queue_wait.p50_upper_ns == 0);
    char small[32];
    ef_telemetry_export_result_t export_result;
    CHECK(disabled_hub->export_pull(small, sizeof small, &export_result) == EF_NOT_SUPPORTED);

    set_active_hub(disabled_hub);
    CHECK(!enabled());
    record_event(valid); // disabled hook early return
    clear_active_hub(disabled_hub.get());
    CHECK(disabled_hub->report(&disabled_report) == EF_OK);
    CHECK(disabled_report.events_seen == 0);
    return 0;
}

int test_ring_bounds_sampling_snapshot_and_export() {
    HubConfig config;
    config.enabled = true;
    config.export_enabled = true;
    config.capacity = EF_TELEMETRY_MIN_CAPACITY; // 16
    config.export_batch_max = 2;
    config.export_min_interval_ns = 1000;
    config.sampling_divisor = 1;
    uint64_t fake_now = 1000;
    auto hub = std::make_shared<TelemetryHub>(config, [&]() { return fake_now; });
    for (uint64_t i = 1; i <= 20; ++i) {
        ef_telemetry_event_t event = base_event(EF_TELEMETRY_EVENT_TASK_STARTED);
        event.task_id = i;
        CHECK(hub->record(event) == EF_OK);
    }
    // Note: event struct has no sequence field; task_id carries identity.
    ef_telemetry_report_t report;
    CHECK(hub->report(&report) == EF_OK);
    CHECK(report.records_capacity == 16);
    CHECK(report.records_stored == 16);
    CHECK(report.events_seen == 20);
    CHECK(report.events_accepted == 20);
    CHECK(report.events_dropped_overflow == 4);
    CHECK(report.events_dropped_invalid == 0);
    CHECK(report.flags & 1u); // partial evidence

    ef_telemetry_query_t query{};
    query.struct_size = sizeof query;
    query.struct_version = EF_TELEMETRY_QUERY_VERSION;
    ef_telemetry_event_t out[16];
    ef_telemetry_snapshot_info_t info{};
    info.struct_size = sizeof info;
    info.struct_version = EF_TELEMETRY_SNAPSHOT_INFO_VERSION;
    CHECK(hub->snapshot(query, out, 16, &info) == EF_OK);
    CHECK(info.stored == 16 && info.total_matched == 16 && info.returned == 16);
    CHECK(info.dropped_overflow == 4 && info.partial_evidence == 1);
    CHECK(out[0].task_id == 5 && out[15].task_id == 20); // ring retained newest 16
    // Capacity-limited snapshot returns newest matching records up to capacity.
    ef_telemetry_event_t two[2];
    CHECK(hub->snapshot(query, two, 2, &info) == EF_OK);
    CHECK(info.total_matched == 16 && info.returned == 2);
    CHECK(two[0].task_id == 5 && two[1].task_id == 6);
    query.run_id = 42;
    CHECK(hub->snapshot(query, out, 16, &info) == EF_OK);
    CHECK(info.total_matched == 0 && info.incomplete == 1);

    // Export: rate-limited batches, revalidation, missed overwritten events.
    char buffer[4096];
    ef_telemetry_export_result_t export_result;
    CHECK(hub->export_pull(buffer, sizeof buffer, &export_result) == EF_OK);
    CHECK(export_result.records_exported == 2);
    CHECK(export_result.bytes_written > 0);
    CHECK(export_result.next_sequence == 7); // sequences 5,6 exported; oldest stored seq=5
    CHECK(strstr(buffer, "ev=6") != NULL);
    CHECK(strstr(buffer, "schema=1") != NULL);
    CHECK(strstr(buffer, "prompt") == NULL && strstr(buffer, "/tmp") == NULL);
    CHECK(hub->export_pull(buffer, sizeof buffer, &export_result) == EF_BUSY);
    CHECK(export_result.rate_limited == 1);
    fake_now += 2000;
    CHECK(hub->export_pull(buffer, sizeof buffer, &export_result) == EF_OK);
    CHECK(export_result.records_exported == 2);
    fake_now += 2000;
    CHECK(hub->export_pull(buffer, sizeof buffer, &export_result) == EF_OK);
    CHECK(export_result.records_exported == 2);
    CHECK(hub->report(&report) == EF_OK);
    CHECK(report.export_missed_records == 4); // sequences 1..4 overwritten before export
    CHECK(report.export_rate_limited_count >= 1);
    CHECK(report.export_rejected_invalid == 0);
    CHECK(report.memory_provenance == EF_TELEMETRY_PROVENANCE_UNKNOWN);

    // Buffer too small for a single record -> EF_QUOTA with no partial write.
    HubConfig tiny_config;
    tiny_config.enabled = true;
    tiny_config.export_enabled = true;
    tiny_config.capacity = 16;
    tiny_config.export_batch_max = 4;
    auto tiny_hub = std::make_shared<TelemetryHub>(tiny_config);
    ef_telemetry_event_t ev = base_event(EF_TELEMETRY_EVENT_RUN_START);
    ev.run_id = 7;
    ev.trace_id = 7;
    CHECK(tiny_hub->record(ev) == EF_OK);
    char tiny_buffer[8];
    ef_telemetry_export_result_t tiny_result;
    CHECK(tiny_hub->export_pull(tiny_buffer, sizeof tiny_buffer, &tiny_result) == EF_QUOTA);
    CHECK(tiny_result.records_exported == 0 && tiny_result.bytes_written == 0);
    char big_buffer[2048];
    CHECK(tiny_hub->export_pull(big_buffer, sizeof big_buffer, &tiny_result) == EF_OK);
    CHECK(tiny_result.records_exported == 1);
    CHECK(strstr(big_buffer, "run=7") != NULL);

    // Sampling: deterministic 1/2 for NODE_START only, other codes unaffected.
    HubConfig sample_config;
    sample_config.enabled = true;
    sample_config.capacity = 32;
    sample_config.sampling_divisor = 2;
    auto sample_hub = std::make_shared<TelemetryHub>(sample_config);
    CHECK(sample_hub->record(base_event(EF_TELEMETRY_EVENT_RUN_START)) == EF_OK);
    for (int i = 0; i < 10; ++i) {
        ef_telemetry_event_t node = base_event(EF_TELEMETRY_EVENT_NODE_START);
        node.node_id = static_cast<uint64_t>(i + 1);
        CHECK(sample_hub->record(node) == EF_OK);
    }
    CHECK(sample_hub->record(base_event(EF_TELEMETRY_EVENT_TASK_STARTED)) == EF_OK);
    CHECK(sample_hub->report(&report) == EF_OK);
    CHECK(report.events_seen == 12);
    CHECK(report.events_accepted == 7); // RUN_START + 5 NODE_START + TASK_STARTED
    CHECK(report.events_dropped_sampled == 5);
    CHECK(report.event_counts[EF_TELEMETRY_EVENT_NODE_START - 1] == 5);
    return 0;
}

int test_metrics_histograms_and_tinycnn_note() {
    HubConfig config;
    config.enabled = true;
    config.capacity = 128;
    auto hub = std::make_shared<TelemetryHub>(config);
    // 20 warm session executions spanning buckets.
    for (int i = 0; i < 20; ++i) {
        ef_telemetry_event_t event = base_event(EF_TELEMETRY_EVENT_SESSION_EXECUTED);
        event.session_id = 1;
        copy_token(event.model_digest, sizeof event.model_digest, make_hex('a'));
        copy_token(event.runtime_id, sizeof event.runtime_id, "executorch");
        copy_token(event.runtime_build, sizeof event.runtime_build, "debug");
        event.service_ns = static_cast<uint64_t>(i + 1) * 1'000'000ull; // 1..20 ms
        event.backend_observed = (i == 0) ? EF_TELEMETRY_BACKEND_CPU : EF_TELEMETRY_BACKEND_UNKNOWN;
        CHECK(hub->record(event) == EF_OK);
    }
    // 2 cold session executions incl one >= 1s overflow bucket.
    for (uint64_t service : {1'000'000ull, 2'000'000'000ull}) {
        ef_telemetry_event_t event = base_event(EF_TELEMETRY_EVENT_SESSION_EXECUTED);
        event.flags = EF_TELEMETRY_EVENT_FLAG_COLD;
        event.session_id = 1;
        event.service_ns = service;
        CHECK(hub->record(event) == EF_OK);
    }
    // 25 task queue-wait samples, separate from service histogram.
    for (int i = 0; i < 25; ++i) {
        ef_telemetry_event_t event = base_event(EF_TELEMETRY_EVENT_TASK_COMPLETE);
        event.task_id = static_cast<uint64_t>(i + 1);
        event.queue_wait_ns = static_cast<uint64_t>(i + 1) * 100'000ull; // 0.1..2.5 ms
        CHECK(hub->record(event) == EF_OK);
    }
    // Session open with estimated resource bytes.
    ef_telemetry_event_t open_event = base_event(EF_TELEMETRY_EVENT_SESSION_OPEN);
    open_event.session_id = 1;
    open_event.load_ns = 5'000'000;
    open_event.resource_estimate_bytes = 30000;
    open_event.resource_provenance = EF_TELEMETRY_PROVENANCE_ESTIMATED;
    CHECK(hub->record(open_event) == EF_OK);
    // 20 pipeline completions.
    for (int i = 0; i < 20; ++i) {
        ef_telemetry_event_t event = base_event(EF_TELEMETRY_EVENT_RUN_END);
        event.run_id = static_cast<uint64_t>(i + 1);
        event.trace_id = event.run_id;
        event.run_status = 1;
        event.duration_ns = static_cast<uint64_t>(i + 1) * 250'000ull;
        CHECK(hub->record(event) == EF_OK);
    }
    ef_telemetry_report_t report;
    CHECK(hub->report(&report) == EF_OK);
    CHECK(report.queue_wait.sample_count == 25);
    CHECK(report.queue_wait.small_sample_warning == 0);
    CHECK(report.queue_wait.provenance == EF_TELEMETRY_PROVENANCE_MEASURED);
    CHECK(report.queue_wait.p50_upper_ns >= 1'300'000 && report.queue_wait.p95_upper_ns >= 2'400'000);
    CHECK(report.service_warm.sample_count == 20);
    CHECK(report.service_warm.small_sample_warning == 0);
    CHECK(report.service_warm.min_ns == 1'000'000 && report.service_warm.max_ns == 20'000'000);
    CHECK(report.service_warm.p50_upper_ns >= 10'000'000);
    CHECK(report.service_cold.sample_count == 2);
    CHECK(report.service_cold.small_sample_warning == 1);
    CHECK(report.service_cold.p50_upper_ns == 0 && report.service_cold.p95_upper_ns == 0);
    CHECK(report.service_cold.overflow_count == 1);
    CHECK(report.session_load.sample_count == 1);
    CHECK(report.pipeline_latency.sample_count == 20);
    CHECK(report.session_opens == 1 && report.session_executions == 22 &&
          report.tasks_completed == 25);
    CHECK(report.memory_provenance == EF_TELEMETRY_PROVENANCE_ESTIMATED);
    CHECK(report.resource_estimate_total_bytes == 30000);
    CHECK(report.last_backend_observed == EF_TELEMETRY_BACKEND_CPU);
    CHECK(report.backend_observed_unknown >= 1 && report.backend_observed_known >= 1);
    // Queue wait and service are mixed from their distinct sources, not each other.
    CHECK(report.service_warm.total_ns ==
          (20ull * 21ull / 2ull) * 1'000'000ull);
    ef_telemetry_inspector_t inspector;
    CHECK(hub->inspect(&inspector) == EF_OK);
    CHECK(inspector.memory_provenance == EF_TELEMETRY_PROVENANCE_ESTIMATED);
    CHECK(inspector.backend_observed_unknown >= 1);
    CHECK(inspector.runs_completed == 20);
    CHECK(inspector.partial_evidence == 0);
    return 0;
}

int test_correlated_m5_m6_trace_and_overhead() {
    // Graph helper using explicit port ids.
    using namespace edgeflow::pipeline;
    Descriptor descriptor;
    descriptor.pipeline_id = "telemetry.chain";
    descriptor.pipeline_version = 1;
    descriptor.schema_version = EF_PIPELINE_SCHEMA_VERSION;
    descriptor.failure_policy = FailurePolicy::FailFast;
    const uint64_t dims2[2] = {1, 2};
    Port in_port;
    in_port.port_id = "in";
    in_port.is_input = true;
    in_port.spec = make_spec(EF_DTYPE_FLOAT32, 2, dims2);
    Port out_port = in_port;
    out_port.port_id = "out";
    out_port.is_input = false;
    Port mid_in = in_port;
    Node n1;
    n1.node_id = 1;
    n1.name = "scale";
    n1.kind = NodeKind::Op;
    n1.op_name = "scale_bias";
    n1.param_count = 2;
    n1.params[0] = 2.0f;
    n1.params[1] = 1.0f;
    n1.ports = {in_port, out_port};
    Node n2;
    n2.node_id = 2;
    n2.name = "id";
    n2.kind = NodeKind::Op;
    n2.op_name = "identity";
    n2.ports = {mid_in, out_port};
    descriptor.nodes = {n1, n2};
    Edge edge;
    edge.from_node = 1;
    edge.from_port = "out";
    edge.to_node = 2;
    edge.to_port = "in";
    edge.kind = EdgeKind::Data;
    edge.condition = Condition::Always;
    descriptor.edges = {edge};
    descriptor.outputs = {{2, "out"}};
    CompileContext context;
    context.resource_limit_bytes = 1000000;
    CompileResult compiled = compile_pipeline(descriptor, context);
    CHECK(compiled.status == EF_OK && compiled.plan != nullptr);

    auto run_chain = [&](size_t iterations, uint64_t* total_ns, bool verify_output) {
        edgeflow::scheduler::Scheduler::InternalConfig m5_config;
        m5_config.worker_count = 1;
        std::shared_ptr<edgeflow::scheduler::Scheduler> m5;
        std::string error;
        CHECK(edgeflow::scheduler::Scheduler::create(m5_config, &m5, &error) == EF_OK);
        for (size_t i = 0; i < iterations; ++i) {
            auto adapter = std::make_shared<M5PipelineScheduler>(m5);
            RunOptions options;
            options.scheduler = adapter;
            options.max_inflight_nodes = 2;
            options.max_live_intermediate_bytes = 65536;
            options.max_live_values = 16;
            auto buffer = Buffer::allocate(in_port.spec.byte_count);
            const float values[2] = {3.0f, 4.0f};
            std::memcpy(edgeflow::BufferAccess::mutable_data(*buffer), values, sizeof values);
            options.inputs.push_back({{1, "in"}, {in_port.spec, buffer}});
            PipelineRun run(*compiled.plan, options);
            std::string validation_error;
            CHECK(run.validate(&validation_error) == EF_OK);
            const uint64_t start = now_ns();
            RunOutcome outcome = run.execute();
            const uint64_t elapsed = now_ns() - start;
            CHECK(outcome.run_status == EF_PIPELINE_RUN_COMPLETED);
            if (verify_output) {
                CHECK(outcome.outputs[0] != nullptr);
                const float* produced =
                    reinterpret_cast<const float*>(outcome.outputs[0]->data());
                CHECK(produced[0] == 7.0f && produced[1] == 9.0f);
            }
            *total_ns += elapsed;
        }
        m5->shutdown();
        return 0;
    };

    // Correlated M6 -> M5 trace with telemetry enabled.
    HubConfig config;
    config.enabled = true;
    config.capacity = 512;
    auto hub = std::make_shared<TelemetryHub>(config);
    set_active_hub(hub);
    uint64_t enabled_ns = 0;
    CHECK(run_chain(1, &enabled_ns, true) == 0);

    ef_telemetry_query_t query{};
    query.struct_size = sizeof query;
    query.struct_version = EF_TELEMETRY_QUERY_VERSION;
    ef_telemetry_event_t events[64];
    ef_telemetry_snapshot_info_t info{};
    info.struct_size = sizeof info;
    info.struct_version = EF_TELEMETRY_SNAPSHOT_INFO_VERSION;
    CHECK(hub->snapshot(query, events, 64, &info) == EF_OK);
    CHECK(info.returned >= 10);
    uint64_t run_id = 0;
    uint64_t trace_id = 0;
    uint64_t run_span = 0;
    uint64_t node1_span = 0;
    uint64_t node2_span = 0;
    bool saw_node_start_1 = false, saw_node_start_2 = false, saw_admission = false;
    bool saw_task_started = false, saw_task_complete = false, saw_node_end = false;
    bool saw_run_end = false;
    for (uint32_t i = 0; i < info.returned; ++i) {
        const auto& event = events[i];
        CHECK(event.struct_size == sizeof(event));
        if (event.event_code == EF_TELEMETRY_EVENT_RUN_START) {
            CHECK(run_id == 0);
            run_id = event.run_id;
            trace_id = event.trace_id;
            run_span = event.span_id;
            CHECK(run_id != 0 && trace_id == run_id && run_span != 0);
        }
        if (event.event_code == EF_TELEMETRY_EVENT_NODE_START) {
            CHECK(event.run_id == run_id && event.trace_id == trace_id);
            CHECK(event.parent_span_id == run_span);
            if (event.node_id == 1) {
                node1_span = event.span_id;
                saw_node_start_1 = true;
            }
            if (event.node_id == 2) {
                node2_span = event.span_id;
                saw_node_start_2 = true;
            }
        }
        if (event.event_code == EF_TELEMETRY_EVENT_ADMISSION_DECISION ||
            event.event_code == EF_TELEMETRY_EVENT_TASK_STARTED ||
            event.event_code == EF_TELEMETRY_EVENT_TASK_COMPLETE) {
            CHECK(event.run_id == run_id && event.trace_id == trace_id);
            CHECK(event.span_id != 0);
            CHECK(event.node_id == 1 || event.node_id == 2);
            CHECK(event.parent_span_id == (event.node_id == 1 ? node1_span : node2_span));
            if (event.event_code == EF_TELEMETRY_EVENT_ADMISSION_DECISION) saw_admission = true;
            if (event.event_code == EF_TELEMETRY_EVENT_TASK_STARTED) saw_task_started = true;
            if (event.event_code == EF_TELEMETRY_EVENT_TASK_COMPLETE) {
                saw_task_complete = true;
                CHECK(event.service_ns > 0 || event.status == EF_OK);
            }
        }
        if (event.event_code == EF_TELEMETRY_EVENT_NODE_END) {
            CHECK(event.run_id == run_id && event.node_id != 0);
            CHECK(event.node_state == 1 && event.status == EF_OK);
            saw_node_end = true;
        }
        if (event.event_code == EF_TELEMETRY_EVENT_RUN_END) {
            CHECK(event.run_id == run_id && event.span_id == run_span);
            CHECK(event.run_status == EF_PIPELINE_RUN_COMPLETED);
            saw_run_end = true;
        }
    }
    CHECK(run_id != 0 && node1_span != 0 && node2_span != 0 && node1_span != node2_span);
    CHECK(saw_node_start_1 && saw_node_start_2 && saw_admission && saw_task_started &&
          saw_task_complete && saw_node_end && saw_run_end);
    ef_telemetry_run_inspection_t inspection;
    CHECK(hub->inspect_run(run_id, &inspection) == EF_OK);
    CHECK(inspection.run_started == 1 && inspection.run_finished == 1);
    CHECK(inspection.incomplete == 0 && inspection.partial_evidence == 0);
    CHECK(inspection.node_started_count == 2 && inspection.node_finished_count == 2);
    CHECK(inspection.nodes_succeeded == 2 && inspection.nodes_failed == 0);
    CHECK(inspection.task_events >= 2);
    CHECK(inspection.terminal_run_status == EF_PIPELINE_RUN_COMPLETED);
    CHECK(inspection.terminal_status == EF_OK);
    CHECK(inspection.pipeline_duration_ns > 0);
    CHECK(hub->inspect_run(999999, &inspection) == EF_OK);
    CHECK(inspection.run_started == 0 && inspection.run_finished == 0 &&
          inspection.incomplete == 1 && inspection.record_count == 0);

    // Scheduler rejection trace: no governor + resource estimate -> reject.
    Descriptor rejected_desc = descriptor;
    rejected_desc.pipeline_id = "telemetry.rejected";
    rejected_desc.nodes[0].resource_estimate_bytes = 100;
    CompileResult rejected_compiled = compile_pipeline(rejected_desc, context);
    CHECK(rejected_compiled.status == EF_OK && rejected_compiled.plan != nullptr);
    {
        edgeflow::scheduler::Scheduler::InternalConfig m5_config;
        m5_config.worker_count = 1;
        std::shared_ptr<edgeflow::scheduler::Scheduler> m5;
        std::string error;
        CHECK(edgeflow::scheduler::Scheduler::create(m5_config, &m5, &error) == EF_OK);
        auto adapter = std::make_shared<M5PipelineScheduler>(m5);
        RunOptions options;
        options.scheduler = adapter;
        options.max_inflight_nodes = 2;
        auto buffer = Buffer::allocate(in_port.spec.byte_count);
        const float values[2] = {3.0f, 4.0f};
        std::memcpy(edgeflow::BufferAccess::mutable_data(*buffer), values, sizeof values);
        options.inputs.push_back({{1, "in"}, {in_port.spec, buffer}});
        PipelineRun run(*rejected_compiled.plan, options);
        std::string validation_error;
        CHECK(run.validate(&validation_error) == EF_OK);
        RunOutcome outcome = run.execute();
        CHECK(outcome.run_status == EF_PIPELINE_RUN_FAILED);
        m5->shutdown();
    }
    ef_telemetry_report_t reject_report;
    CHECK(hub->report(&reject_report) == EF_OK);
    CHECK(reject_report.admission_reject >= 1);
    CHECK(reject_report.runs_failed >= 1);
    CHECK(reject_report.last_failure_reason != EF_TELEMETRY_REASON_NONE);

    // Paired overhead comparison: disabled hub vs enabled hub over same runs.
    auto disabled_hub = std::make_shared<TelemetryHub>(HubConfig{});
    set_active_hub(disabled_hub);
    const size_t iterations = 60;
    uint64_t disabled_ns = 0;
    CHECK(run_chain(iterations, &disabled_ns, false) == 0);
    ef_telemetry_report_t disabled_report;
    CHECK(disabled_hub->report(&disabled_report) == EF_OK);
    CHECK(disabled_report.events_seen == 0);

    HubConfig enabled_config;
    enabled_config.enabled = true;
    enabled_config.capacity = 1024;
    auto enabled_hub = std::make_shared<TelemetryHub>(enabled_config);
    set_active_hub(enabled_hub);
    uint64_t enabled_total_ns = 0;
    CHECK(run_chain(iterations, &enabled_total_ns, false) == 0);
    ef_telemetry_report_t enabled_report;
    CHECK(enabled_hub->report(&enabled_report) == EF_OK);
    CHECK(enabled_report.events_accepted >= iterations * 8);
    clear_active_hub(enabled_hub.get());
    const uint64_t disabled_per_run = disabled_ns / iterations;
    const uint64_t enabled_per_run = enabled_total_ns / iterations;
    const uint64_t events_per_run = enabled_report.events_accepted / iterations;
    std::printf("M7_METRIC overhead_disabled_ns_per_run %llu\n",
                static_cast<unsigned long long>(disabled_per_run));
    std::printf("M7_METRIC overhead_enabled_ns_per_run %llu\n",
                static_cast<unsigned long long>(enabled_per_run));
    std::printf("M7_METRIC overhead_enabled_events_per_run %llu\n",
                static_cast<unsigned long long>(events_per_run));
    return 0;
}

}  // namespace

int main() {
    if (test_schema_privacy_validation_and_disabled() != 0) return 1;
    if (test_ring_bounds_sampling_snapshot_and_export() != 0) return 1;
    if (test_metrics_histograms_and_tinycnn_note() != 0) return 1;
    if (test_correlated_m5_m6_trace_and_overhead() != 0) return 1;
    std::printf("M7 telemetry unit OK\n");
    return 0;
}
