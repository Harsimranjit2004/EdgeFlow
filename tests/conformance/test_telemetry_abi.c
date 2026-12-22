/* M7 conformance — public C11 ABI only (core/include/edgeflow/*.h).
 *
 * Covers telemetry config/disabled early-return, closed schema/privacy
 * validation probes, bounded ring/drop/loss accounting, snapshot filters,
 * report metrics/histograms/provenance, export pull batching/rate-limit/
 * privacy-filtered lines, inspector/run reconstruction, and a real correlated
 * TinyCNN run through M6 -> M5 -> M4 sessions with session eviction evidence.
 * Prints M7_CASE/M7_METRIC lines consumed by scripts/run_m7_telemetry_gate.py.
 */
#include <edgeflow/edgeflow.h>
#include "fixtures/m3_runtime_fixtures.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(condition)                                                          \
    do {                                                                          \
        if (!(condition)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s (last error: \"%s\")\n", __FILE__,    \
                    __LINE__, #condition, ef_last_error_message());               \
            return 1;                                                             \
        }                                                                         \
    } while (0)

#define PASS_CASE(name) printf("M7_CASE %s PASS\n", name)
#define M7_ATOL 1e-5
#define M7_RTOL 1e-4

extern int ef_test_register_runtime_provider(void);
extern int ef_test_clear_runtime_provider(void);

static void event_init(ef_telemetry_event_t* e, ef_telemetry_event_code_t code) {
    memset(e, 0, sizeof(*e));
    e->struct_size = sizeof(*e);
    e->struct_version = EF_TELEMETRY_EVENT_VERSION;
    e->event_code = code;
    e->timestamp_monotonic_ns = 100;
    e->wall_clock_unix_ns = 1700000000;
    e->status = EF_OK;
    e->reason_code = EF_TELEMETRY_REASON_NONE;
    e->resource_provenance = EF_TELEMETRY_PROVENANCE_UNKNOWN;
    e->backend_observed = EF_TELEMETRY_BACKEND_UNKNOWN;
}

static void config_init(ef_telemetry_config_t* c) {
    memset(c, 0, sizeof(*c));
    c->struct_size = sizeof(*c);
    c->struct_version = EF_TELEMETRY_CONFIG_VERSION;
    c->enabled = 0;
    c->export_enabled = 0;
    c->capacity = 256;
    c->export_batch_max = 16;
    c->export_min_interval_ns = 0;
    c->sampling_divisor = 1;
}

static void fill_validation(ef_telemetry_validation_t* v) {
    memset(v, 0, sizeof(*v));
    v->struct_size = sizeof(*v);
    v->struct_version = EF_TELEMETRY_VALIDATION_VERSION;
}

static void fill_query(ef_telemetry_query_t* q) {
    memset(q, 0, sizeof(*q));
    q->struct_size = sizeof(*q);
    q->struct_version = EF_TELEMETRY_QUERY_VERSION;
}

static void fill_snapshot_info(ef_telemetry_snapshot_info_t* i) {
    memset(i, 0, sizeof(*i));
    i->struct_size = sizeof(*i);
    i->struct_version = EF_TELEMETRY_SNAPSHOT_INFO_VERSION;
}

static void fill_report(ef_telemetry_report_t* r) {
    memset(r, 0, sizeof(*r));
    r->struct_size = sizeof(*r);
    r->struct_version = EF_TELEMETRY_REPORT_VERSION;
}

static void fill_inspector(ef_telemetry_inspector_t* i) {
    memset(i, 0, sizeof(*i));
    i->struct_size = sizeof(*i);
    i->struct_version = EF_TELEMETRY_INSPECTOR_VERSION;
}

static void fill_run_inspection(ef_telemetry_run_inspection_t* i) {
    memset(i, 0, sizeof(*i));
    i->struct_size = sizeof(*i);
    i->struct_version = EF_TELEMETRY_RUN_INSPECTION_VERSION;
}

static void fill_export_result(ef_telemetry_export_result_t* r) {
    memset(r, 0, sizeof(*r));
    r->struct_size = sizeof(*r);
    r->struct_version = EF_TELEMETRY_EXPORT_RESULT_VERSION;
}

static unsigned char* read_file(const char* path, size_t expected) {
    FILE* file = fopen(path, "rb");
    if (file == NULL) return NULL;
    unsigned char* data = (unsigned char*)malloc(expected);
    if (data == NULL) {
        fclose(file);
        return NULL;
    }
    const size_t got = fread(data, 1, expected, file);
    fclose(file);
    if (got != expected) {
        free(data);
        return NULL;
    }
    return data;
}

static void port_init(ef_pipeline_port_t* port, const char* id, uint32_t direction,
                      ef_dtype_t dtype, uint32_t rank, const uint64_t* dims) {
    memset(port, 0, sizeof(*port));
    port->struct_size = sizeof(*port);
    port->struct_version = EF_PIPELINE_PORT_VERSION;
    snprintf(port->port_id, sizeof port->port_id, "%s", id);
    port->direction = direction;
    port->dtype = dtype;
    port->rank = rank;
    for (uint32_t i = 0; i < rank && i < EF_MAX_TENSOR_RANK; ++i) port->dims[i] = dims[i];
}

static void node_init(ef_pipeline_node_t* node, uint32_t id, const char* name,
                      ef_pipeline_node_kind_t kind) {
    memset(node, 0, sizeof(*node));
    node->struct_size = sizeof(*node);
    node->struct_version = EF_PIPELINE_NODE_VERSION;
    node->node_id = id;
    snprintf(node->name, sizeof node->name, "%s", name);
    node->kind = kind;
    node->failure_policy = EF_PIPELINE_FAILURE_INHERIT;
    node->aggregation_policy = EF_PIPELINE_AGGREGATION_NONE;
    node->task_class = EF_TASK_CLASS_INTERACTIVE;
    node->priority = 3;
}

static void edge_init(ef_pipeline_edge_t* edge, uint32_t from, const char* from_port,
                      uint32_t to, const char* to_port, ef_pipeline_edge_kind_t kind,
                      ef_pipeline_condition_t condition) {
    memset(edge, 0, sizeof(*edge));
    edge->struct_size = sizeof(*edge);
    edge->struct_version = EF_PIPELINE_EDGE_VERSION;
    edge->from_node = from;
    snprintf(edge->from_port, sizeof edge->from_port, "%s", from_port);
    edge->to_node = to;
    snprintf(edge->to_port, sizeof edge->to_port, "%s", to_port);
    edge->kind = kind;
    edge->condition = condition;
}

static void output_init(ef_pipeline_graph_output_t* output, uint32_t node_id,
                        const char* port_id) {
    memset(output, 0, sizeof(*output));
    output->struct_size = sizeof(*output);
    output->struct_version = EF_PIPELINE_OUTPUT_VERSION;
    output->node_id = node_id;
    snprintf(output->port_id, sizeof output->port_id, "%s", port_id);
}

static void descriptor_init(ef_pipeline_descriptor_t* d, const char* id, uint64_t version) {
    memset(d, 0, sizeof(*d));
    d->struct_size = sizeof(*d);
    d->struct_version = EF_PIPELINE_DESCRIPTOR_VERSION;
    snprintf(d->pipeline_id, sizeof d->pipeline_id, "%s", id);
    d->pipeline_version = version;
    d->schema_version = EF_PIPELINE_SCHEMA_VERSION;
    d->failure_policy = EF_PIPELINE_FAILURE_FAIL_FAST;
}

static void compile_inputs_init(ef_pipeline_compile_inputs_t* in) {
    memset(in, 0, sizeof(*in));
    in->struct_size = sizeof(*in);
    in->struct_version = EF_PIPELINE_COMPILE_INPUTS_VERSION;
    in->resource_limit_bytes = 10000000;
}

static void fact_init(ef_pipeline_model_fact_t* fact, const char* model_id, const char* digest) {
    memset(fact, 0, sizeof(*fact));
    fact->struct_size = sizeof(*fact);
    fact->struct_version = EF_PIPELINE_MODEL_FACT_VERSION;
    snprintf(fact->model_id, sizeof fact->model_id, "%s", model_id);
    fact->model_version = 1;
    snprintf(fact->variant, sizeof fact->variant, "%s", "fp32");
    snprintf(fact->manifest_digest, sizeof fact->manifest_digest, "%s", digest);
    snprintf(fact->runtime_id, sizeof fact->runtime_id, "%s", "executorch");
    snprintf(fact->runtime_version, sizeof fact->runtime_version, "%s", "1.5.0");
    snprintf(fact->runtime_build_id, sizeof fact->runtime_build_id, "%s", "debug");
    fact->capability_snapshot_key[0] = '\0';
    for (size_t i = 0; i < EF_MODEL_DIGEST_HEX; ++i) fact->capability_snapshot_key[i] = 'b';
    fact->trusted = 1;
    fact->compatible = 1;
    fact->stale = 0;
}

static void scheduler_config_init(ef_scheduler_config_t* c, ef_session_manager_t* manager) {
    memset(c, 0, sizeof *c);
    c->struct_size = sizeof *c;
    c->struct_version = EF_SCHEDULER_CONFIG_VERSION;
    c->session_manager = manager;
    c->worker_count = 1;
    c->queue_capacity_background = 4;
    c->queue_capacity_interactive = 4;
    c->queue_capacity_system = 2;
    c->aging_interval_ns = 1000000;
    c->aging_boost_per_interval = 1;
    c->estimate_confidence_min = 50;
    c->policy_version = EF_SCHEDULER_POLICY_VERSION;
}

static void run_options_init(ef_pipeline_run_options_t* o, ef_scheduler_t* scheduler) {
    memset(o, 0, sizeof(*o));
    o->struct_size = sizeof(*o);
    o->struct_version = EF_PIPELINE_RUN_OPTIONS_VERSION;
    o->scheduler = scheduler;
    o->max_inflight_nodes = 2;
    o->max_live_intermediate_bytes = 1048576;
    o->max_live_values = 32;
}

static void result_init(ef_pipeline_result_t* r, ef_pipeline_node_status_t* nodes,
                        uint32_t node_capacity, ef_buf_t** outputs, uint32_t output_capacity) {
    memset(r, 0, sizeof(*r));
    r->struct_size = sizeof(*r);
    r->struct_version = EF_PIPELINE_RESULT_VERSION;
    r->node_statuses = nodes;
    r->node_status_capacity = node_capacity;
    r->output_bufs = outputs;
    r->output_capacity = output_capacity;
    for (uint32_t i = 0; i < node_capacity; ++i) {
        memset(&nodes[i], 0, sizeof(nodes[i]));
        nodes[i].struct_size = sizeof(nodes[i]);
        nodes[i].struct_version = EF_PIPELINE_NODE_STATUS_VERSION;
    }
}

typedef struct {
    char model_id[65];
    char variant[33];
    char precision[17];
    char backend[17];
    char quality[17];
    char license[33];
    char format[17];
    char runtime_id[33];
    char required_precision[17];
    char required_backend[17];
    uint64_t capabilities;
    char artifact_path[EF_MODEL_ARTIFACT_PATH_MAX + 1];
    char artifact_sha[EF_MODEL_DIGEST_HEX + 1];
    uint64_t artifact_size;
    ef_model_artifact_t artifact;
    ef_model_manifest_t manifest;
} ManifestHold;

static void manifest_hold_init(ManifestHold* h, const char* model_id, int64_t version) {
    memset(h, 0, sizeof *h);
    snprintf(h->model_id, sizeof h->model_id, "%s", model_id);
    snprintf(h->variant, sizeof h->variant, "%s", "fp32");
    snprintf(h->precision, sizeof h->precision, "%s", "fp32");
    snprintf(h->backend, sizeof h->backend, "%s", "cpu");
    snprintf(h->quality, sizeof h->quality, "%s", "full");
    snprintf(h->license, sizeof h->license, "%s", "Apache-2.0");
    snprintf(h->format, sizeof h->format, "%s", "pte");
    snprintf(h->runtime_id, sizeof h->runtime_id, "%s", "");
    snprintf(h->required_precision, sizeof h->required_precision, "%s", "fp32");
    snprintf(h->required_backend, sizeof h->required_backend, "%s", "cpu");
    h->capabilities = EF_MODEL_CAP_CPU;
    snprintf(h->artifact_path, sizeof h->artifact_path, "%s", M3_TINYCNN_PATH);
    snprintf(h->artifact_sha, sizeof h->artifact_sha, "%s", M3_TINYCNN_SHA);
    h->artifact_size = M3_TINYCNN_SIZE;
    memset(&h->artifact, 0, sizeof h->artifact);
    h->artifact.struct_size = sizeof h->artifact;
    h->artifact.struct_version = EF_MODEL_ARTIFACT_VERSION;
    h->artifact.path = h->artifact_path;
    h->artifact.size_bytes = h->artifact_size;
    memcpy(h->artifact.sha256, h->artifact_sha, EF_MODEL_DIGEST_HEX + 1);
    ef_model_manifest_t* m = &h->manifest;
    memset(m, 0, sizeof *m);
    m->struct_size = sizeof *m;
    m->struct_version = EF_MODEL_MANIFEST_VERSION;
    m->schema_version = EF_MODEL_MANIFEST_SCHEMA_VERSION;
    m->model_id = h->model_id;
    m->version = version;
    m->variant = h->variant;
    m->precision = h->precision;
    m->backend = h->backend;
    m->quality = h->quality;
    m->license = h->license;
    m->sbom_ref = "";
    m->artifacts = &h->artifact;
    m->artifact_count = 1;
    m->input.struct_size = sizeof m->input;
    m->input.struct_version = EF_MODEL_TENSOR_CONTRACT_VERSION;
    m->input.dtype = EF_DTYPE_FLOAT32;
    m->input.rank = 4;
    m->input.dimensions[0] = 1;
    m->input.dimensions[1] = 3;
    m->input.dimensions[2] = 32;
    m->input.dimensions[3] = 32;
    m->output.struct_size = sizeof m->output;
    m->output.struct_version = EF_MODEL_TENSOR_CONTRACT_VERSION;
    m->output.dtype = EF_DTYPE_FLOAT32;
    m->output.rank = 2;
    m->output.dimensions[0] = 1;
    m->output.dimensions[1] = 10;
    m->constraints.struct_size = sizeof m->constraints;
    m->constraints.struct_version = EF_MODEL_CONSTRAINTS_VERSION;
    m->constraints.format = h->format;
    m->constraints.min_abi_version = 1;
    m->constraints.min_runtime_major = 1;
    m->constraints.min_runtime_minor = 0;
    m->constraints.min_runtime_patch = 0;
    m->constraints.runtime_id = h->runtime_id;
    m->constraints.required_precision = h->required_precision;
    m->constraints.required_backend = h->required_backend;
    m->constraints.required_op_count = 0;
    m->constraints.required_capabilities = h->capabilities;
}

static const M3RuntimeCase* find_v1_case(void) {
    for (unsigned i = 0; i < M3_RUNTIME_CASE_COUNT; ++i) {
        if (strcmp(M3_RUNTIME_CASES[i].name, "TINYCNN_VALID") == 0) return &M3_RUNTIME_CASES[i];
    }
    return NULL;
}

static ef_trust_store_t* make_store(const char* root, const char* publisher,
                                    const unsigned char pub[32]) {
    ef_trust_key_t key;
    memset(&key, 0, sizeof key);
    key.struct_size = sizeof key;
    key.struct_version = EF_TRUST_KEY_VERSION;
    snprintf(key.publisher_id, sizeof key.publisher_id, "%s", publisher);
    snprintf(key.key_id, sizeof key.key_id, "%s", "key-a");
    key.algorithm = "ed25519";
    memcpy(key.public_key, pub, 32);
    key.key_state = EF_TRUST_KEY_ACTIVE;
    ef_trust_store_config_t config;
    memset(&config, 0, sizeof config);
    config.struct_size = sizeof config;
    config.struct_version = EF_TRUST_STORE_CONFIG_VERSION;
    config.storage_root = root;
    config.keys = &key;
    config.key_count = 1;
    config.min_signatures = 1;
    config.max_clock_skew_seconds = 300;
    ef_trust_store_t* store = NULL;
    if (ef_trust_store_create(&config, &store) != EF_OK) return NULL;
    return store;
}

static int compare_output(const float* actual, const float* expected, size_t count,
                          double* max_error) {
    int all_ok = 1;
    double worst = 0.0;
    for (size_t i = 0; i < count; ++i) {
        const double reference = (double)expected[i];
        const double diff = fabs((double)actual[i] - reference);
        const double allowed = M7_ATOL + M7_RTOL * fabs(reference);
        if (diff > worst) worst = diff;
        if (diff > allowed) all_ok = 0;
    }
    *max_error = worst;
    return all_ok;
}

int main(int argc, char** argv) {
    if (argc < 4) {
        fprintf(stderr, "usage: %s <tinycnn.pte> <input.f32> <expected.f32>\n", argv[0]);
        return 2;
    }
    const char* model_path = argv[1];
    const char* input_path = argv[2];
    const char* expected_path = argv[3];
    const size_t input_bytes = (size_t)(1 * 3 * 32 * 32) * sizeof(float);
    const size_t output_bytes = (size_t)10 * sizeof(float);
    unsigned char* input_data = read_file(input_path, input_bytes);
    CHECK(input_data != NULL);
    unsigned char* expected_raw = read_file(expected_path, output_bytes);
    CHECK(expected_raw != NULL);
    const float* expected = (const float*)expected_raw;
    ef_tensor_desc_t tiny_input;
    memset(&tiny_input, 0, sizeof tiny_input);
    tiny_input.struct_size = sizeof tiny_input;
    tiny_input.struct_version = EF_TENSOR_DESC_VERSION;
    tiny_input.dtype = EF_DTYPE_FLOAT32;
    tiny_input.rank = 4;
    tiny_input.shape[0] = 1;
    tiny_input.shape[1] = 3;
    tiny_input.shape[2] = 32;
    tiny_input.shape[3] = 32;
    tiny_input.data = input_data;
    tiny_input.data_size = input_bytes;

    /* 1. Config validation, disabled early return and closed schema/privacy. */
    {
        ef_telemetry_t* telemetry = NULL;
        ef_telemetry_config_t config;
        config_init(&config);
        CHECK(ef_telemetry_configure(NULL, &telemetry) == EF_INVALID_ARGUMENT &&
              telemetry == NULL);
        CHECK(ef_telemetry_configure(&config, NULL) == EF_INVALID_ARGUMENT);
        config.struct_version = 2;
        CHECK(ef_telemetry_configure(&config, &telemetry) == EF_INVALID_ARGUMENT);
        config_init(&config);
        config.capacity = 4;
        CHECK(ef_telemetry_configure(&config, &telemetry) == EF_INVALID_ARGUMENT);
        config_init(&config);
        config.capacity = 2000;
        CHECK(ef_telemetry_configure(&config, &telemetry) == EF_INVALID_ARGUMENT);
        config_init(&config);
        config.export_batch_max = 0;
        CHECK(ef_telemetry_configure(&config, &telemetry) == EF_INVALID_ARGUMENT);
        config_init(&config);
        config.sampling_divisor = 0;
        CHECK(ef_telemetry_configure(&config, &telemetry) == EF_INVALID_ARGUMENT);
        config_init(&config);
        config.enabled = 0;
        CHECK(ef_telemetry_configure(&config, &telemetry) == EF_OK && telemetry != NULL);
        ef_telemetry_event_t invalid;
        event_init(&invalid, EF_TELEMETRY_EVENT_RUN_START);
        invalid.struct_version = 99;
        CHECK(ef_telemetry_emit(telemetry, &invalid) == EF_OK); // disabled early return
        ef_telemetry_report_t report;
        fill_report(&report);
        CHECK(ef_telemetry_report(telemetry, &report) == EF_OK);
        CHECK(report.enabled == 0 && report.events_seen == 0 && report.records_stored == 0);
        CHECK(report.queue_wait.sample_count == 0 && report.queue_wait.p50_upper_ns == 0);
        ef_telemetry_inspector_t inspector;
        fill_inspector(&inspector);
        CHECK(ef_telemetry_inspect(telemetry, &inspector) == EF_OK);
        CHECK(inspector.enabled == 0 && inspector.partial_evidence == 0);
        char export_buffer[64];
        ef_telemetry_export_result_t export_result;
        fill_export_result(&export_result);
        CHECK(ef_telemetry_export_pull(telemetry, export_buffer, sizeof export_buffer,
                                       &export_result) == EF_NOT_SUPPORTED);
        ef_telemetry_query_t query;
        fill_query(&query);
        ef_telemetry_snapshot_info_t info;
        fill_snapshot_info(&info);
        CHECK(ef_telemetry_snapshot(telemetry, &query, NULL, 0, &info) == EF_OK);
        CHECK(info.stored == 0 && info.returned == 0);
        ef_telemetry_destroy(telemetry);
        fill_report(&report);
        CHECK(ef_telemetry_report(telemetry, &report) == EF_INVALID_HANDLE);
        ef_telemetry_destroy(NULL);

        // Pure validator privacy/schema probes.
        ef_telemetry_event_t valid;
        event_init(&valid, EF_TELEMETRY_EVENT_SESSION_EXECUTED);
        for (int i = 0; i < EF_MODEL_DIGEST_HEX; ++i) valid.model_digest[i] = 'a';
        valid.model_digest[EF_MODEL_DIGEST_HEX] = '\0';
        snprintf(valid.runtime_id, sizeof valid.runtime_id, "%s", "executorch");
        snprintf(valid.runtime_build, sizeof valid.runtime_build, "%s", "debug");
        valid.output_dtype = EF_DTYPE_FLOAT32;
        valid.output_rank = 2;
        valid.output_dims[0] = 1;
        valid.output_dims[1] = 10;
        valid.service_ns = 1000;
        ef_telemetry_validation_t validation;
        fill_validation(&validation);
        CHECK(ef_telemetry_validate_event(&valid, &validation) == EF_OK);
        CHECK(validation.code == EF_TELEMETRY_VALIDATION_OK);

        ef_telemetry_event_t bad = valid;
        bad.struct_version = 2;
        CHECK(ef_telemetry_validate_event(&bad, &validation) == EF_NOT_SUPPORTED);
        CHECK(validation.code == EF_TELEMETRY_VALIDATION_UNSUPPORTED_SCHEMA);
        bad = valid;
        snprintf(bad.runtime_id, sizeof bad.runtime_id, "%s", "/tmp/image.png");
        CHECK(ef_telemetry_validate_event(&bad, &validation) == EF_INVALID_ARGUMENT);
        CHECK(validation.code == EF_TELEMETRY_VALIDATION_FORBIDDEN_PRIVACY);
        bad = valid;
        snprintf(bad.runtime_id, sizeof bad.runtime_id, "%s", "user@example.com");
        CHECK(ef_telemetry_validate_event(&bad, &validation) == EF_INVALID_ARGUMENT);
        CHECK(validation.code == EF_TELEMETRY_VALIDATION_FORBIDDEN_PRIVACY);
        bad = valid;
        memset(bad.model_digest, 'G', EF_MODEL_DIGEST_HEX);
        bad.model_digest[EF_MODEL_DIGEST_HEX] = '\0';
        CHECK(ef_telemetry_validate_event(&bad, &validation) == EF_INVALID_ARGUMENT);
        CHECK(validation.code == EF_TELEMETRY_VALIDATION_FORBIDDEN_PRIVACY);
        bad = valid;
        bad.output_rank = EF_MAX_TENSOR_RANK + 1;
        CHECK(ef_telemetry_validate_event(&bad, &validation) == EF_QUOTA);
        CHECK(validation.code == EF_TELEMETRY_VALIDATION_OVER_BOUND);
        bad = valid;
        bad.event_code = 99;
        CHECK(ef_telemetry_validate_event(&bad, &validation) == EF_INVALID_ARGUMENT);
        CHECK(validation.code == EF_TELEMETRY_VALIDATION_INVALID_FIELD);
    }
    PASS_CASE("telemetry_config_disabled_and_schema_privacy");

    /* 2. Bounded ring, sampling/drops, report histograms/provenance, export
     * rate/batch/privacy-filtered lines, inspector health. */
    {
        ef_telemetry_config_t config;
        config_init(&config);
        config.enabled = 1;
        config.export_enabled = 1;
        config.capacity = 16;
        config.export_batch_max = 2;
        config.export_min_interval_ns = 1000000000ull;
        config.sampling_divisor = 1;
        ef_telemetry_t* telemetry = NULL;
        CHECK(ef_telemetry_configure(&config, &telemetry) == EF_OK && telemetry != NULL);

        ef_telemetry_event_t event;
        event_init(&event, EF_TELEMETRY_EVENT_RUN_START);
        event.struct_version = 2;
        CHECK(ef_telemetry_emit(telemetry, &event) == EF_NOT_SUPPORTED);
        event_init(&event, EF_TELEMETRY_EVENT_RUN_START);
        snprintf(event.runtime_id, sizeof event.runtime_id, "%s", "../escape");
        CHECK(ef_telemetry_emit(telemetry, &event) == EF_INVALID_ARGUMENT);
        ef_telemetry_report_t report;
        fill_report(&report);
        CHECK(ef_telemetry_report(telemetry, &report) == EF_OK);
        CHECK(report.events_dropped_invalid == 2 && report.records_stored == 0);

        // 20 accepted events into capacity-16 ring: 4 oldest overwritten.
        for (int i = 1; i <= 20; ++i) {
            event_init(&event, EF_TELEMETRY_EVENT_TASK_STARTED);
            event.task_id = (uint64_t)i;
            event.run_id = (uint64_t)(100 + i);
            event.trace_id = event.run_id;
            event.span_id = (uint64_t)(500 + i);
            event.parent_span_id = 600;
            event.model_digest[0] = '\0';
            if (ef_telemetry_emit(telemetry, &event) != EF_OK) return 1;
        }
        fill_report(&report);
        CHECK(ef_telemetry_report(telemetry, &report) == EF_OK);
        CHECK(report.records_capacity == 16 && report.records_stored == 16);
        CHECK(report.events_seen == 22 && report.events_accepted == 20);
        CHECK(report.events_dropped_overflow == 4 && report.events_dropped_invalid == 2);
        CHECK((report.flags & 1u) != 0);
        CHECK(report.pipeline_latency.sample_count == 0);
        CHECK(report.pipeline_latency.small_sample_warning == 1);

        ef_telemetry_query_t query;
        fill_query(&query);
        ef_telemetry_event_t records[16];
        ef_telemetry_snapshot_info_t info;
        fill_snapshot_info(&info);
        CHECK(ef_telemetry_snapshot(telemetry, &query, records, 16, &info) == EF_OK);
        CHECK(info.stored == 16 && info.total_matched == 16 && info.returned == 16);
        CHECK(info.dropped_overflow == 4 && info.partial_evidence == 1);
        CHECK(records[0].task_id == 5 && records[15].task_id == 20);
        query.run_id = 105;
        fill_snapshot_info(&info);
        CHECK(ef_telemetry_snapshot(telemetry, &query, records, 16, &info) == EF_OK);
        CHECK(info.total_matched == 1 && records[0].task_id == 5);
        CHECK(info.incomplete == 1); // no RUN_START/RUN_END for run query
        query.run_id = 999999;
        fill_snapshot_info(&info);
        CHECK(ef_telemetry_snapshot(telemetry, &query, records, 16, &info) == EF_OK);
        CHECK(info.total_matched == 0 && info.incomplete == 1);

        char buffer[4096];
        ef_telemetry_export_result_t export_result;
        fill_export_result(&export_result);
        CHECK(ef_telemetry_export_pull(telemetry, buffer, sizeof buffer, &export_result) == EF_OK);
        CHECK(export_result.records_exported == 2 && export_result.bytes_written > 0);
        CHECK(strstr(buffer, "schema=1") != NULL);
        CHECK(strstr(buffer, "ev=6") != NULL);
        CHECK(strstr(buffer, "image.png") == NULL && strstr(buffer, "prompt") == NULL);
        fill_export_result(&export_result);
        CHECK(ef_telemetry_export_pull(telemetry, buffer, sizeof buffer, &export_result) ==
              EF_BUSY);
        CHECK(export_result.rate_limited == 1);
        fill_report(&report);
        CHECK(ef_telemetry_report(telemetry, &report) == EF_OK);
        CHECK(report.export_rate_limited_count >= 1);
        CHECK(report.export_missed_records == 4);

        ef_telemetry_inspector_t inspector;
        fill_inspector(&inspector);
        CHECK(ef_telemetry_inspect(telemetry, &inspector) == EF_OK);
        CHECK(inspector.enabled == 1 && inspector.export_enabled == 1);
        CHECK(inspector.partial_evidence == 1 && inspector.dropped_overflow == 4);
        CHECK(inspector.memory_provenance == EF_TELEMETRY_PROVENANCE_UNKNOWN);
        CHECK(inspector.backend_observed_unknown >= 16);
        CHECK(inspector.latest_run_id != 0);
        ef_telemetry_destroy(telemetry);

        // Histogram/report semantics through public emit with fake-free samples.
        config_init(&config);
        config.enabled = 1;
        config.capacity = 256;
        CHECK(ef_telemetry_configure(&config, &telemetry) == EF_OK);
        for (int i = 0; i < 20; ++i) {
            event_init(&event, EF_TELEMETRY_EVENT_SESSION_EXECUTED);
            event.session_id = 7;
            event.service_ns = (uint64_t)(i + 1) * 1000000ull;
            CHECK(ef_telemetry_emit(telemetry, &event) == EF_OK);
        }
        for (int i = 0; i < 2; ++i) {
            event_init(&event, EF_TELEMETRY_EVENT_SESSION_EXECUTED);
            event.session_id = 7;
            event.flags = EF_TELEMETRY_EVENT_FLAG_COLD;
            event.service_ns = (uint64_t)(i + 1) * 1000000ull;
            CHECK(ef_telemetry_emit(telemetry, &event) == EF_OK);
        }
        for (int i = 0; i < 4; ++i) {
            event_init(&event, EF_TELEMETRY_EVENT_TASK_COMPLETE);
            event.task_id = (uint64_t)(i + 1);
            event.queue_wait_ns = (uint64_t)(i + 1) * 1000000ull;
            CHECK(ef_telemetry_emit(telemetry, &event) == EF_OK);
        }
        event_init(&event, EF_TELEMETRY_EVENT_SESSION_OPEN);
        event.session_id = 7;
        event.load_ns = 5000000;
        event.resource_estimate_bytes = 33000;
        event.resource_provenance = EF_TELEMETRY_PROVENANCE_ESTIMATED;
        event.backend_observed = EF_TELEMETRY_BACKEND_CPU;
        CHECK(ef_telemetry_emit(telemetry, &event) == EF_OK);
        event_init(&event, EF_TELEMETRY_EVENT_RUN_END);
        event.run_id = 55;
        event.trace_id = 55;
        event.run_status = EF_PIPELINE_RUN_COMPLETED;
        event.duration_ns = 2000000;
        CHECK(ef_telemetry_emit(telemetry, &event) == EF_OK);
        fill_report(&report);
        CHECK(ef_telemetry_report(telemetry, &report) == EF_OK);
        CHECK(report.service_warm.sample_count == 20);
        CHECK(report.service_warm.small_sample_warning == 0);
        CHECK(report.service_warm.p50_upper_ns > 0 && report.service_warm.p95_upper_ns > 0);
        CHECK(report.service_cold.sample_count == 2);
        CHECK(report.service_cold.small_sample_warning == 1);
        CHECK(report.service_cold.p50_upper_ns == 0 && report.service_cold.p95_upper_ns == 0);
        CHECK(report.queue_wait.sample_count == 4);
        CHECK(report.queue_wait.small_sample_warning == 1);
        CHECK(report.session_load.sample_count == 1);
        CHECK(report.pipeline_latency.sample_count == 1);
        CHECK(report.session_opens == 1 && report.session_executions == 22);
        CHECK(report.memory_provenance == EF_TELEMETRY_PROVENANCE_ESTIMATED);
        CHECK(report.resource_estimate_total_bytes == 33000);
        CHECK(report.backend_observed_known >= 1 && report.last_backend_observed ==
              EF_TELEMETRY_BACKEND_CPU);
        CHECK(report.queue_wait.provenance == EF_TELEMETRY_PROVENANCE_MEASURED);
        CHECK(report.service_warm.provenance == EF_TELEMETRY_PROVENANCE_MEASURED);
        fill_inspector(&inspector);
        CHECK(ef_telemetry_inspect(telemetry, &inspector) == EF_OK);
        CHECK(inspector.memory_provenance == EF_TELEMETRY_PROVENANCE_ESTIMATED);
        CHECK(inspector.last_backend_observed == EF_TELEMETRY_BACKEND_CPU);
        CHECK(inspector.runs_completed == 1 && inspector.session_evictions == 0);
        ef_telemetry_run_inspection_t run_info;
        fill_run_inspection(&run_info);
        CHECK(ef_telemetry_inspect_run(telemetry, 55, &run_info) == EF_OK);
        CHECK(run_info.run_started == 0 && run_info.run_finished == 1 &&
              run_info.incomplete == 1); // missing RUN_START -> incomplete honestly
        CHECK(run_info.terminal_run_status == EF_PIPELINE_RUN_COMPLETED);
        ef_telemetry_destroy(telemetry);
    }
    PASS_CASE("telemetry_ring_metrics_report_and_export");

    /* 3. Real correlated M6 -> M5 -> M4 TinyCNN run, repeated cold/warm,
     * session eviction, and failed/deadline runs inspected via IDs. */
    {
        ef_telemetry_config_t telemetry_config;
        config_init(&telemetry_config);
        telemetry_config.enabled = 1;
        telemetry_config.export_enabled = 1;
        telemetry_config.capacity = 512;
        telemetry_config.export_batch_max = 4;
        telemetry_config.export_min_interval_ns = 0;
        ef_telemetry_t* telemetry = NULL;
        CHECK(ef_telemetry_configure(&telemetry_config, &telemetry) == EF_OK);

        ef_scheduler_config_t plain_scheduler_config;
        scheduler_config_init(&plain_scheduler_config, NULL);
        ef_scheduler_t* plain_scheduler = NULL;
        CHECK(ef_scheduler_create(&plain_scheduler_config, &plain_scheduler) == EF_OK);

        // Pure-op conditional/failure graph for failed + deadline trace.
        const uint64_t cond_dims[1] = {1};
        const uint64_t data_dims[2] = {1, 2};
        ef_pipeline_port_t cond_in_port, cond_out_port, branch_in, branch_out;
        port_init(&cond_in_port, "cond", 1, EF_DTYPE_INT32, 1, cond_dims);
        port_init(&cond_out_port, "cond_out", 2, EF_DTYPE_INT32, 1, cond_dims);
        port_init(&branch_in, "in", 1, EF_DTYPE_FLOAT32, 2, data_dims);
        port_init(&branch_out, "out", 2, EF_DTYPE_FLOAT32, 2, data_dims);
        ef_pipeline_node_t cond_node, branch_node;
        node_init(&cond_node, 1, "cond", EF_PIPELINE_NODE_OP);
        snprintf(cond_node.op_name, sizeof cond_node.op_name, "%s", "identity");
        ef_pipeline_port_t cond_ports[2] = {cond_in_port, cond_out_port};
        cond_node.ports = cond_ports;
        cond_node.port_count = 2;
        node_init(&branch_node, 2, "branch", EF_PIPELINE_NODE_OP);
        snprintf(branch_node.op_name, sizeof branch_node.op_name, "%s", "identity");
        ef_pipeline_port_t branch_ports[2] = {branch_in, branch_out};
        branch_node.ports = branch_ports;
        branch_node.port_count = 2;
        ef_pipeline_node_t small_nodes[2] = {cond_node, branch_node};
        ef_pipeline_edge_t cond_edge;
        edge_init(&cond_edge, 1, "cond_out", 2, "", EF_PIPELINE_EDGE_CONDITION,
                  EF_PIPELINE_CONDITION_TRUE);
        ef_pipeline_graph_output_t small_output;
        output_init(&small_output, 2, "out");
        ef_pipeline_descriptor_t small_desc;
        descriptor_init(&small_desc, "abi.telemetry-small", 1);
        small_desc.nodes = small_nodes;
        small_desc.node_count = 2;
        small_desc.edges = &cond_edge;
        small_desc.edge_count = 1;
        small_desc.outputs = &small_output;
        small_desc.output_count = 1;
        ef_pipeline_compile_inputs_t small_compile;
        compile_inputs_init(&small_compile);
        ef_pipeline_plan_t* small_plan = NULL;
        ef_pipeline_diagnostic_t diagnostic;
        memset(&diagnostic, 0, sizeof diagnostic);
        diagnostic.struct_size = sizeof diagnostic;
        diagnostic.struct_version = EF_PIPELINE_DIAGNOSTIC_VERSION;
        CHECK(ef_pipeline_compile(&small_desc, &small_compile, &small_plan, &diagnostic) ==
              EF_OK && small_plan != NULL);
        int32_t cond_invalid = 2;
        int32_t cond_valid = 1;
        const float branch_values[2] = {1.0f, 2.0f};
        ef_tensor_desc_t cond_tensor, branch_tensor;
        memset(&cond_tensor, 0, sizeof cond_tensor);
        memset(&branch_tensor, 0, sizeof branch_tensor);
        cond_tensor.struct_size = sizeof cond_tensor;
        cond_tensor.struct_version = EF_TENSOR_DESC_VERSION;
        cond_tensor.dtype = EF_DTYPE_INT32;
        cond_tensor.rank = 1;
        cond_tensor.shape[0] = 1;
        cond_tensor.data = &cond_invalid;
        cond_tensor.data_size = sizeof(int32_t);
        branch_tensor.struct_size = sizeof branch_tensor;
        branch_tensor.struct_version = EF_TENSOR_DESC_VERSION;
        branch_tensor.dtype = EF_DTYPE_FLOAT32;
        branch_tensor.rank = 2;
        branch_tensor.shape[0] = 1;
        branch_tensor.shape[1] = 2;
        branch_tensor.data = branch_values;
        branch_tensor.data_size = sizeof(branch_values);
        ef_pipeline_input_binding_t small_bindings[2];
        memset(small_bindings, 0, sizeof small_bindings);
        for (int i = 0; i < 2; ++i) {
            small_bindings[i].struct_size = sizeof small_bindings[i];
            small_bindings[i].struct_version = EF_PIPELINE_INPUT_BINDING_VERSION;
        }
        small_bindings[0].node_id = 1;
        snprintf(small_bindings[0].port_id, sizeof small_bindings[0].port_id, "%s", "cond");
        small_bindings[0].input = &cond_tensor;
        small_bindings[1].node_id = 2;
        snprintf(small_bindings[1].port_id, sizeof small_bindings[1].port_id, "%s", "in");
        small_bindings[1].input = &branch_tensor;
        ef_pipeline_node_status_t small_statuses[2];
        ef_buf_t* small_outputs[1] = {NULL};
        ef_pipeline_result_t small_result;
        ef_pipeline_run_options_t small_run_options;
        run_options_init(&small_run_options, plain_scheduler);
        small_run_options.inputs = small_bindings;
        small_run_options.input_count = 2;
        result_init(&small_result, small_statuses, 2, small_outputs, 1);
        CHECK(ef_pipeline_run(small_plan, &small_run_options, &small_result) ==
              EF_INVALID_ARGUMENT);
        CHECK(small_result.run_status == EF_PIPELINE_RUN_FAILED);

        // Pre-expired deadline run: explicit DEADLINE_EXCEEDED trace.
        cond_tensor.data = &cond_valid;
        small_run_options.deadline_offset_ns = 1;
        small_outputs[0] = NULL;
        result_init(&small_result, small_statuses, 2, small_outputs, 1);
        CHECK(ef_pipeline_run(small_plan, &small_run_options, &small_result) == EF_TIMEOUT);
        CHECK(small_result.run_status == EF_PIPELINE_RUN_DEADLINE_EXCEEDED);
        ef_pipeline_plan_destroy(small_plan);
        ef_scheduler_destroy(plain_scheduler);

        // Real TinyCNN M6 graph under telemetry, run cold then warm.
        char base[400];
        const char* parent = getenv("TMPDIR");
        if (parent == NULL || parent[0] == '\0') parent = "/tmp";
        snprintf(base, sizeof base, "%s/m7-telemetry-XXXXXX", parent);
        CHECK(mkdtemp(base) != NULL);
        char registry_root[512];
        snprintf(registry_root, sizeof registry_root, "%s/registry", base);
        CHECK(ef_test_register_runtime_provider() == 0);
        ef_model_registry_config_t registry_config = {
            sizeof registry_config, EF_MODEL_REGISTRY_CONFIG_VERSION, registry_root, 0, 0};
        ef_model_registry_t* registry = NULL;
        CHECK(ef_model_registry_create(&registry_config, &registry) == EF_OK && registry != NULL);
        const M3RuntimeCase* v1_case = find_v1_case();
        CHECK(v1_case != NULL);
        ManifestHold manifest;
        manifest_hold_init(&manifest, v1_case->model_id, 1);
        ef_trust_signature_t signature;
        memset(&signature, 0, sizeof signature);
        signature.struct_size = sizeof signature;
        signature.struct_version = EF_TRUST_SIGNATURE_VERSION;
        snprintf(signature.key_id, sizeof signature.key_id, "%s", "key-a");
        signature.algorithm = "ed25519";
        memcpy(signature.signature, v1_case->signature, 64);
        ef_signed_manifest_t signed_manifest;
        memset(&signed_manifest, 0, sizeof signed_manifest);
        signed_manifest.struct_size = sizeof signed_manifest;
        signed_manifest.struct_version = EF_TRUST_SIGNED_MANIFEST_VERSION;
        signed_manifest.manifest = &manifest.manifest;
        snprintf(signed_manifest.publisher_id, sizeof signed_manifest.publisher_id, "%s",
                 v1_case->publisher_id);
        signed_manifest.metadata_version = v1_case->metadata_version;
        signed_manifest.rollback_epoch = v1_case->rollback_epoch;
        signed_manifest.issued_at_unix = v1_case->issued_at;
        signed_manifest.expires_at_unix = v1_case->expires_at;
        signed_manifest.signatures = &signature;
        signed_manifest.signature_count = 1;
        char trust_root[512];
        snprintf(trust_root, sizeof trust_root, "%s/trust", base);
        ef_trust_store_t* trust = make_store(trust_root, v1_case->publisher_id, M3_PUBLIC_KEY_A);
        CHECK(trust != NULL);
        ef_trust_verdict_report_t verdict;
        ef_model_record_t record;
        memset(&verdict, 0, sizeof verdict);
        memset(&record, 0, sizeof record);
        verdict.struct_size = sizeof verdict;
        verdict.struct_version = EF_TRUST_VERDICT_VERSION;
        record.struct_size = sizeof record;
        record.struct_version = EF_MODEL_RECORD_VERSION;
        CHECK(ef_model_import_signed(registry, trust, &signed_manifest, NULL, model_path, 0,
                                     1700000000, &verdict, &record) == EF_OK);
        CHECK(verdict.verdict == EF_TRUST_VERDICT_TRUSTED);
        ef_runtime_capabilities_t caps;
        memset(&caps, 0, sizeof caps);
        caps.struct_size = sizeof caps;
        caps.struct_version = EF_RUNTIME_CAPABILITIES_VERSION;
        CHECK(ef_runtime_probe_capabilities(&caps) == EF_OK);
        ef_runtime_resolution_t resolution;
        memset(&resolution, 0, sizeof resolution);
        resolution.struct_size = sizeof resolution;
        resolution.struct_version = EF_RUNTIME_RESOLUTION_VERSION;
        CHECK(ef_runtime_resolve_model(registry, "tinycnn", 1, "fp32", NULL, &caps, &verdict,
                                       &resolution) == EF_OK);
        CHECK(resolution.verdict == EF_MODEL_VERDICT_COMPATIBLE);
        ef_session_manager_config_t session_config;
        memset(&session_config, 0, sizeof session_config);
        session_config.struct_size = sizeof session_config;
        session_config.struct_version = EF_SESSION_MANAGER_CONFIG_VERSION;
        session_config.registry = registry;
        session_config.max_sessions = 2;
        session_config.max_active_leases_per_session = 2;
        session_config.max_concurrent_executions = 1;
        session_config.quarantine_failure_threshold = 3;
        session_config.memory_budget_bytes = 100000;
        session_config.safety_reserve_bytes = 10000;
        session_config.model_residency_estimate_bytes = 30000;
        session_config.runtime_overhead_estimate_bytes = 5000;
        session_config.working_set_estimate_bytes = 2000;
        ef_session_manager_t* manager = NULL;
        CHECK(ef_session_manager_create(&session_config, &manager) == EF_OK && manager != NULL);
        ef_session_open_options_t open_options;
        memset(&open_options, 0, sizeof open_options);
        open_options.struct_size = sizeof open_options;
        open_options.struct_version = EF_SESSION_OPEN_OPTIONS_VERSION;
        open_options.device_platform = "host-macos-arm64";
        open_options.execution_config = "sync-default";
        open_options.precision = "fp32";
        open_options.backend = "cpu";
        ef_session_t* session = NULL;
        CHECK(ef_session_open(manager, &resolution, &open_options, &session) == EF_OK &&
              session != NULL);

        const uint64_t image_dims[4] = {1, 3, 32, 32};
        const uint64_t logits_dims[2] = {1, 10};
        ef_pipeline_port_t image_port, logits_port, op_in_port, op_out_port;
        port_init(&image_port, "image", 1, EF_DTYPE_FLOAT32, 4, image_dims);
        port_init(&logits_port, "logits", 2, EF_DTYPE_FLOAT32, 2, logits_dims);
        port_init(&op_in_port, "in", 1, EF_DTYPE_FLOAT32, 2, logits_dims);
        port_init(&op_out_port, "out", 2, EF_DTYPE_FLOAT32, 2, logits_dims);
        ef_pipeline_node_t model_nodes[2];
        node_init(&model_nodes[0], 1, "tinycnn", EF_PIPELINE_NODE_MODEL);
        snprintf(model_nodes[0].model_id, sizeof model_nodes[0].model_id, "%s", "tinycnn");
        model_nodes[0].model_version = 1;
        snprintf(model_nodes[0].variant, sizeof model_nodes[0].variant, "%s", "fp32");
        snprintf(model_nodes[0].manifest_digest, sizeof model_nodes[0].manifest_digest, "%s",
                 record.manifest_digest);
        ef_pipeline_port_t model_ports[2] = {image_port, logits_port};
        model_nodes[0].ports = model_ports;
        model_nodes[0].port_count = 2;
        node_init(&model_nodes[1], 2, "post", EF_PIPELINE_NODE_OP);
        snprintf(model_nodes[1].op_name, sizeof model_nodes[1].op_name, "%s", "scale_bias");
        model_nodes[1].param_count = 2;
        model_nodes[1].params[0] = 2.0f;
        model_nodes[1].params[1] = 1.0f;
        ef_pipeline_port_t op_ports[2] = {op_in_port, op_out_port};
        model_nodes[1].ports = op_ports;
        model_nodes[1].port_count = 2;
        ef_pipeline_edge_t model_edge;
        edge_init(&model_edge, 1, "logits", 2, "in", EF_PIPELINE_EDGE_DATA,
                  EF_PIPELINE_CONDITION_ALWAYS);
        ef_pipeline_graph_output_t model_output;
        output_init(&model_output, 2, "out");
        ef_pipeline_descriptor_t model_desc;
        descriptor_init(&model_desc, "abi.telemetry-tinycnn", 1);
        model_desc.nodes = model_nodes;
        model_desc.node_count = 2;
        model_desc.edges = &model_edge;
        model_desc.edge_count = 1;
        model_desc.outputs = &model_output;
        model_desc.output_count = 1;
        ef_pipeline_model_fact_t fact;
        fact_init(&fact, "tinycnn", record.manifest_digest);
        snprintf(fact.runtime_id, sizeof fact.runtime_id, "%s", caps.runtime_id);
        snprintf(fact.runtime_version, sizeof fact.runtime_version, "%s", caps.runtime_version);
        snprintf(fact.runtime_build_id, sizeof fact.runtime_build_id, "%s", caps.build_id);
        snprintf(fact.capability_snapshot_key, sizeof fact.capability_snapshot_key, "%s",
                 caps.snapshot_key);
        ef_pipeline_compile_inputs_t model_compile;
        compile_inputs_init(&model_compile);
        model_compile.capabilities = &caps;
        model_compile.model_facts = &fact;
        model_compile.model_fact_count = 1;
        ef_pipeline_plan_t* model_plan = NULL;
        CHECK(ef_pipeline_compile(&model_desc, &model_compile, &model_plan, &diagnostic) ==
              EF_OK && model_plan != NULL);
        ef_scheduler_config_t manager_scheduler_config;
        scheduler_config_init(&manager_scheduler_config, manager);
        ef_scheduler_t* manager_scheduler = NULL;
        CHECK(ef_scheduler_create(&manager_scheduler_config, &manager_scheduler) == EF_OK);
        ef_pipeline_session_binding_t session_binding;
        memset(&session_binding, 0, sizeof session_binding);
        session_binding.struct_size = sizeof session_binding;
        session_binding.struct_version = EF_PIPELINE_SESSION_BINDING_VERSION;
        snprintf(session_binding.model_id, sizeof session_binding.model_id, "%s", "tinycnn");
        session_binding.model_version = 1;
        snprintf(session_binding.variant, sizeof session_binding.variant, "%s", "fp32");
        snprintf(session_binding.manifest_digest, sizeof session_binding.manifest_digest, "%s",
                 record.manifest_digest);
        session_binding.session = session;
        ef_pipeline_input_binding_t model_input_binding;
        memset(&model_input_binding, 0, sizeof model_input_binding);
        model_input_binding.struct_size = sizeof model_input_binding;
        model_input_binding.struct_version = EF_PIPELINE_INPUT_BINDING_VERSION;
        model_input_binding.node_id = 1;
        snprintf(model_input_binding.port_id, sizeof model_input_binding.port_id, "%s", "image");
        model_input_binding.input = &tiny_input;
        ef_pipeline_node_status_t model_statuses[2];
        ef_buf_t* model_outputs[1] = {NULL};
        ef_pipeline_result_t model_result;
        ef_pipeline_run_options_t model_run;
        run_options_init(&model_run, manager_scheduler);
        model_run.inputs = &model_input_binding;
        model_run.input_count = 1;
        model_run.sessions = &session_binding;
        model_run.session_count = 1;
        result_init(&model_result, model_statuses, 2, model_outputs, 1);
        CHECK(ef_pipeline_run(model_plan, &model_run, &model_result) == EF_OK);
        CHECK(model_result.run_status == EF_PIPELINE_RUN_COMPLETED);
        double max_error = 0.0;
        const void* view = NULL;
        size_t size = 0;
        CHECK(model_outputs[0] != NULL &&
              ef_buf_data(model_outputs[0], &view, &size) == EF_OK && size == output_bytes);
        float expected_scaled[10];
        for (int i = 0; i < 10; ++i) expected_scaled[i] = expected[i] * 2.0f + 1.0f;
        CHECK(compare_output((const float*)view, expected_scaled, 10, &max_error));
        ef_buf_release(model_outputs[0]);
        // Second run: same session warm execution.
        model_outputs[0] = NULL;
        result_init(&model_result, model_statuses, 2, model_outputs, 1);
        CHECK(ef_pipeline_run(model_plan, &model_run, &model_result) == EF_OK);
        CHECK(model_result.run_status == EF_PIPELINE_RUN_COMPLETED);
        ef_buf_release(model_outputs[0]);

        // Inspect real correlated events.
        ef_telemetry_query_t query;
        fill_query(&query);
        ef_telemetry_event_t events[256];
        ef_telemetry_snapshot_info_t info;
        fill_snapshot_info(&info);
        CHECK(ef_telemetry_snapshot(telemetry, &query, events, 256, &info) == EF_OK);
        CHECK(info.returned > 20);
        uint64_t latest_run = 0;
        uint64_t latest_trace = 0;
        int saw_session_open = 0, saw_session_exec = 0, saw_task_complete = 0;
        int saw_session_cold = 0, saw_session_warm = 0, saw_session_correlated = 0;
        for (uint32_t i = 0; i < info.returned; ++i) {
            const ef_telemetry_event_t* e = &events[i];
            if (e->event_code == EF_TELEMETRY_EVENT_SESSION_OPEN) saw_session_open++;
            if (e->event_code == EF_TELEMETRY_EVENT_SESSION_EXECUTED) {
                saw_session_exec++;
                if ((e->flags & EF_TELEMETRY_EVENT_FLAG_COLD) != 0) saw_session_cold++;
                else saw_session_warm++;
                CHECK(e->session_id != 0);
                CHECK(strlen(e->model_digest) == EF_MODEL_DIGEST_HEX);
                if (e->run_id != 0 && e->trace_id != 0 && e->parent_span_id != 0) {
                    saw_session_correlated++;
                }
            }
            if (e->event_code == EF_TELEMETRY_EVENT_TASK_COMPLETE) {
                saw_task_complete++;
                CHECK(e->run_id != 0 && e->trace_id != 0 && e->span_id != 0 &&
                      e->parent_span_id != 0);
                latest_run = e->run_id;
                latest_trace = e->trace_id;
            }
        }
        CHECK(saw_session_open >= 1 && saw_session_exec >= 2 && saw_task_complete >= 2);
        CHECK(saw_session_cold >= 1 && saw_session_warm >= 1);
        CHECK(saw_session_correlated >= 2);
        CHECK(latest_run != 0 && latest_trace == latest_run);
        ef_telemetry_run_inspection_t run_info;
        fill_run_inspection(&run_info);
        CHECK(ef_telemetry_inspect_run(telemetry, latest_run, &run_info) == EF_OK);
        CHECK(run_info.run_started == 1 && run_info.run_finished == 1);
        CHECK(run_info.incomplete == 0 && run_info.partial_evidence == 0);
        CHECK(run_info.nodes_succeeded == 2);
        CHECK(run_info.task_events >= 2 && run_info.session_events >= 1);
        CHECK(run_info.terminal_run_status == EF_PIPELINE_RUN_COMPLETED);

        // Evict idle session via memory pressure -> eviction trace.
        CHECK(ef_session_manager_apply_memory_pressure(manager, 100) == EF_OK);
        fill_query(&query);
        query.event_code = EF_TELEMETRY_EVENT_SESSION_EVICTED;
        fill_snapshot_info(&info);
        CHECK(ef_telemetry_snapshot(telemetry, &query, events, 256, &info) == EF_OK);
        CHECK(info.total_matched >= 1);
        CHECK(events[0].reason_code == EF_TELEMETRY_REASON_SESSION_EVICTED);

        ef_telemetry_report_t report;
        fill_report(&report);
        CHECK(ef_telemetry_report(telemetry, &report) == EF_OK);
        CHECK(report.session_opens >= 1 && report.session_executions >= 2);
        CHECK(report.session_evictions >= 1);
        CHECK(report.queue_wait.sample_count >= 2);
        CHECK(report.service_cold.sample_count >= 1);
        CHECK(report.service_warm.sample_count >= 1);
        CHECK(report.service_cold.provenance == EF_TELEMETRY_PROVENANCE_MEASURED);
        CHECK(report.memory_provenance == EF_TELEMETRY_PROVENANCE_ESTIMATED);
        CHECK(report.resource_estimate_total_bytes > 0);
        CHECK(report.backend_observed_unknown >= 1);
        CHECK(report.runs_failed >= 1); // predicate failure + deadline run
        CHECK(report.nodes_failed >= 1 && report.nodes_skipped >= 1);
        ef_telemetry_inspector_t inspector;
        fill_inspector(&inspector);
        CHECK(ef_telemetry_inspect(telemetry, &inspector) == EF_OK);
        CHECK(inspector.session_evictions >= 1);
        CHECK(inspector.last_failure_reason != EF_TELEMETRY_REASON_NONE);
        CHECK(inspector.memory_provenance == EF_TELEMETRY_PROVENANCE_ESTIMATED);
        CHECK(inspector.runs_failed >= 1);
        char export_buffer[8192];
        ef_telemetry_export_result_t export_result;
        fill_export_result(&export_result);
        CHECK(ef_telemetry_export_pull(telemetry, export_buffer, sizeof export_buffer,
                                       &export_result) == EF_OK);
        CHECK(export_result.records_exported >= 1 && export_result.bytes_written > 0);
        CHECK(strstr(export_buffer, "schema=1") != NULL);
        CHECK(strstr(export_buffer, "ev=") != NULL);

        printf("M7_METRIC parity_max_abs_error %.9g\n", max_error);
        printf("M7_METRIC correlated_run_id %llu\n", (unsigned long long)latest_run);
        printf("M7_METRIC telemetry_records_total %u\n", info.stored);

        ef_pipeline_plan_destroy(model_plan);
        ef_scheduler_destroy(manager_scheduler);
        CHECK(ef_session_close(session) == EF_OK);
        CHECK(ef_session_release(session) == EF_OK);
        CHECK(ef_session_manager_shutdown(manager) == EF_OK);
        ef_session_manager_destroy(manager);
        ef_test_clear_runtime_provider();
        ef_trust_store_destroy(trust);
        ef_model_registry_destroy(registry);
        ef_telemetry_destroy(telemetry);
    }
    PASS_CASE("telemetry_real_tinycnn_correlated_trace_and_inspector");

    free(input_data);
    free(expected_raw);
    printf("M7 ABI OK: telemetry schema/privacy, bounded sink/export, metrics/report, correlated M4/M5/M6 trace and inspector passed\n");
    return 0;
}
