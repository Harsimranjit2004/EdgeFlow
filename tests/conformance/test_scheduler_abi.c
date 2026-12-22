/* M5 conformance — public C11 ABI only (core/include/edgeflow/*.h).
 *
 * Exercises scheduler config/policy validation, deterministic admission
 * reasons, strict/best-effort estimates, deadlines, resource reservation via
 * the M4 session manager governor, task lifecycle/wait/output/cancel/release,
 * stats, shutdown/destroy stale handles, and one real TinyCNN session task
 * executed by M5 workers through M4 sessions. Prints M5_CASE/M5_METRIC lines
 * consumed by scripts/run_m5_scheduler_gate.py.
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

#define PASS_CASE(name) printf("M5_CASE %s PASS\n", name)
#define M5_ATOL 1e-5
#define M5_RTOL 1e-4

extern int ef_test_register_runtime_provider(void);
extern int ef_test_clear_runtime_provider(void);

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

static int compare_output(const float* actual, const float* expected, size_t count,
                          double* max_error) {
    int all_ok = 1;
    double worst = 0.0;
    for (size_t i = 0; i < count; ++i) {
        const double reference = (double)expected[i];
        const double diff = fabs((double)actual[i] - reference);
        const double allowed = M5_ATOL + M5_RTOL * fabs(reference);
        if (diff > worst) worst = diff;
        if (diff > allowed) all_ok = 0;
    }
    *max_error = worst;
    return all_ok;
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

static void scheduler_config_init(ef_scheduler_config_t* c, ef_session_manager_t* manager,
                                  uint32_t workers) {
    memset(c, 0, sizeof *c);
    c->struct_size = sizeof *c;
    c->struct_version = EF_SCHEDULER_CONFIG_VERSION;
    c->session_manager = manager;
    c->worker_count = workers;
    c->queue_capacity_background = 2;
    c->queue_capacity_interactive = 2;
    c->queue_capacity_system = 1;
    c->aging_interval_ns = 1000000;
    c->aging_boost_per_interval = 1;
    c->estimate_confidence_min = 50;
    c->policy_version = EF_SCHEDULER_POLICY_VERSION;
}

static void task_desc_init(ef_scheduler_task_desc_t* d, const char* id) {
    memset(d, 0, sizeof *d);
    d->struct_size = sizeof *d;
    d->struct_version = EF_SCHEDULER_TASK_DESC_VERSION;
    snprintf(d->request_id, sizeof d->request_id, "%s", id);
    d->task_class = EF_TASK_CLASS_INTERACTIVE;
    d->priority = 1;
    d->deadline_offset_ns = 0;
    d->service_estimate_ns = 1000;
    d->estimate_confidence = 80;
    d->resource_bytes = 0;
    d->policy_mode = EF_TASK_POLICY_STRICT;
    d->session = NULL;
    d->input = NULL;
    d->flags = 0;
}

static void task_status_init(ef_scheduler_task_status_t* s) {
    memset(s, 0, sizeof *s);
    s->struct_size = sizeof *s;
    s->struct_version = EF_SCHEDULER_TASK_STATUS_VERSION;
}

static void scheduler_stats_init(ef_scheduler_stats_t* s) {
    memset(s, 0, sizeof *s);
    s->struct_size = sizeof *s;
    s->struct_version = EF_SCHEDULER_STATS_VERSION;
}

static ef_scheduler_stats_t get_stats(const ef_scheduler_t* scheduler) {
    ef_scheduler_stats_t stats;
    scheduler_stats_init(&stats);
    if (ef_scheduler_get_stats(scheduler, &stats) != EF_OK) stats.flags = 0xffffffffu;
    return stats;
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
    ef_tensor_desc_t input_desc;
    memset(&input_desc, 0, sizeof input_desc);
    input_desc.struct_size = sizeof input_desc;
    input_desc.struct_version = EF_TENSOR_DESC_VERSION;
    input_desc.dtype = EF_DTYPE_FLOAT32;
    input_desc.rank = 4;
    input_desc.shape[0] = 1;
    input_desc.shape[1] = 3;
    input_desc.shape[2] = 32;
    input_desc.shape[3] = 32;
    input_desc.data = input_data;
    input_desc.data_size = input_bytes;

    char base[400];
    const char* parent = getenv("TMPDIR");
    if (parent == NULL || parent[0] == '\0') parent = "/tmp";
    snprintf(base, sizeof base, "%s/m5-scheduler-XXXXXX", parent);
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
    session_config.max_concurrent_executions = 2;
    session_config.quarantine_failure_threshold = 3;
    session_config.memory_budget_bytes = 100000;
    session_config.safety_reserve_bytes = 10000; // effective 90000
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

    double overall_max_error = 0.0;

    /* 1. Config, policy version, handle validation and stats struct checks. */
    {
        ef_scheduler_t* scheduler = NULL;
        CHECK(ef_scheduler_create(NULL, &scheduler) == EF_INVALID_ARGUMENT && scheduler == NULL);
        ef_scheduler_config_t config;
        scheduler_config_init(&config, manager, 2);
        config.struct_version = 2;
        CHECK(ef_scheduler_create(&config, &scheduler) == EF_INVALID_ARGUMENT);
        config.struct_version = EF_SCHEDULER_CONFIG_VERSION;
        config.policy_version = 99;
        CHECK(ef_scheduler_create(&config, &scheduler) == EF_NOT_SUPPORTED);
        scheduler_config_init(&config, manager, 0);
        CHECK(ef_scheduler_create(&config, &scheduler) == EF_INVALID_ARGUMENT);
        scheduler_config_init(&config, manager, 2);
        config.queue_capacity_interactive = 0;
        CHECK(ef_scheduler_create(&config, &scheduler) == EF_INVALID_ARGUMENT);
        scheduler_config_init(&config, manager, 2);
        config.aging_interval_ns = 0;
        CHECK(ef_scheduler_create(&config, &scheduler) == EF_INVALID_ARGUMENT);
        scheduler_config_init(&config, (ef_session_manager_t*)(uintptr_t)0x1234, 2);
        CHECK(ef_scheduler_create(&config, &scheduler) == EF_INVALID_HANDLE);
        scheduler_config_init(&config, manager, 2);
        CHECK(ef_scheduler_create(&config, &scheduler) == EF_OK && scheduler != NULL);
        ef_scheduler_stats_t stats;
        scheduler_stats_init(&stats);
        stats.struct_version = 77;
        CHECK(ef_scheduler_get_stats(scheduler, &stats) == EF_NOT_SUPPORTED);
        stats = get_stats(scheduler);
        CHECK(stats.flags == 0);
        CHECK(stats.policy_version == EF_SCHEDULER_POLICY_VERSION);
        CHECK(stats.worker_count == 2);
        CHECK(stats.queued_total == 0 && stats.running == 0);
        CHECK(ef_scheduler_cancel(NULL) == EF_INVALID_HANDLE);
        CHECK(ef_scheduler_task_release(NULL) == EF_INVALID_HANDLE);
        ef_scheduler_task_status_t status;
        task_status_init(&status);
        CHECK(ef_scheduler_task_wait(NULL, 0, &status) == EF_INVALID_HANDLE);
        ef_scheduler_destroy(NULL);
        ef_scheduler_destroy(scheduler);
        stats = get_stats(scheduler);
        CHECK(stats.flags == 0xffffffffu); // stale scheduler token
    }
    PASS_CASE("scheduler_config_handle_validation");

    /* 2. Admission policy reasons and M4 budget reservation checks. */
    {
        ef_scheduler_config_t config;
        scheduler_config_init(&config, manager, 1);
        ef_scheduler_t* scheduler = NULL;
        CHECK(ef_scheduler_create(&config, &scheduler) == EF_OK);
        ef_scheduler_task_desc_t desc;
        ef_scheduler_decision_t decision;
        ef_scheduler_task_t* task = NULL;

        task_desc_init(&desc, "bad-class");
        desc.task_class = 99;
        CHECK(ef_scheduler_submit(scheduler, &desc, &task, &decision) == EF_INVALID_ARGUMENT);
        CHECK(task == NULL && decision.outcome == EF_SCHEDULER_OUTCOME_REJECT);
        CHECK(decision.reason == EF_SCHEDULER_REASON_INVALID_DESCRIPTOR);
        task_desc_init(&desc, "bad-priority");
        desc.priority = 32;
        CHECK(ef_scheduler_submit(scheduler, &desc, &task, &decision) == EF_INVALID_ARGUMENT);
        CHECK(decision.reason == EF_SCHEDULER_REASON_INVALID_DESCRIPTOR);

        task_desc_init(&desc, "strict-unknown");
        desc.service_estimate_ns = 0;
        desc.estimate_confidence = 0;
        desc.resource_bytes = 500;
        CHECK(ef_scheduler_submit(scheduler, &desc, &task, &decision) == EF_NOT_SUPPORTED);
        CHECK(task == NULL && decision.outcome == EF_SCHEDULER_OUTCOME_REJECT);
        CHECK(decision.reason == EF_SCHEDULER_REASON_ESTIMATE_UNKNOWN);

        task_desc_init(&desc, "best-effort-unknown");
        desc.policy_mode = EF_TASK_POLICY_BEST_EFFORT;
        desc.service_estimate_ns = 0;
        desc.estimate_confidence = 0;
        CHECK(ef_scheduler_submit(scheduler, &desc, &task, &decision) == EF_OK && task != NULL);
        CHECK(decision.outcome == EF_SCHEDULER_OUTCOME_QUEUE);
        CHECK(decision.reason == EF_SCHEDULER_REASON_ESTIMATE_UNKNOWN);
        ef_scheduler_task_status_t status;
        task_status_init(&status);
        CHECK(ef_scheduler_task_wait(task, 5000000000ULL, &status) == EF_OK);
        CHECK(status.state == EF_TASK_STATE_COMPLETED && status.result_status == EF_OK);
        CHECK(ef_scheduler_task_release(task) == EF_OK);
        CHECK(ef_scheduler_task_release(task) == EF_INVALID_HANDLE);

        task_desc_init(&desc, "admit-known");
        desc.deadline_offset_ns = 5000000000ULL;
        desc.service_estimate_ns = 1000;
        desc.estimate_confidence = 80;
        CHECK(ef_scheduler_submit(scheduler, &desc, &task, &decision) == EF_OK);
        CHECK(decision.outcome == EF_SCHEDULER_OUTCOME_ADMIT);
        CHECK(decision.reason == EF_SCHEDULER_REASON_NONE);
        task_status_init(&status);
        CHECK(ef_scheduler_task_wait(task, 5000000000ULL, &status) == EF_OK);
        CHECK(status.state == EF_TASK_STATE_COMPLETED);
        CHECK(ef_scheduler_task_release(task) == EF_OK);

        // Absolute deadline already expired.
        task_desc_init(&desc, "expired");
        desc.deadline_offset_ns = 1; // absolute monotonic ns 1: long past
        desc.flags = EF_SCHEDULER_TASK_FLAG_DEADLINE_ABSOLUTE;
        CHECK(ef_scheduler_submit(scheduler, &desc, &task, &decision) == EF_TIMEOUT);
        CHECK(task == NULL && decision.reason == EF_SCHEDULER_REASON_DEADLINE_EXPIRED);

        // Infeasible deadline: known service estimate exceeds remaining time.
        task_desc_init(&desc, "infeasible");
        desc.deadline_offset_ns = 1000;
        desc.service_estimate_ns = 1000000;
        desc.estimate_confidence = 90;
        CHECK(ef_scheduler_submit(scheduler, &desc, &task, &decision) == EF_TIMEOUT);
        CHECK(decision.reason == EF_SCHEDULER_REASON_DEADLINE_INFEASIBLE);

        // Oversize resource request against effective budget 90000.
        task_desc_init(&desc, "oversize");
        desc.resource_bytes = 200000;
        CHECK(ef_scheduler_submit(scheduler, &desc, &task, &decision) == EF_QUOTA);
        CHECK(decision.reason == EF_SCHEDULER_REASON_OVERSIZE);

        // Input without a session is invalid.
        task_desc_init(&desc, "input-without-session");
        desc.input = &input_desc;
        CHECK(ef_scheduler_submit(scheduler, &desc, &task, &decision) == EF_INVALID_ARGUMENT);

        // Accepted resource reservation is accounted and released on completion.
        ef_session_manager_stats_t session_stats;
        memset(&session_stats, 0, sizeof session_stats);
        session_stats.struct_size = sizeof session_stats;
        session_stats.struct_version = EF_SESSION_MANAGER_STATS_VERSION;
        CHECK(ef_session_manager_get_stats(manager, &session_stats) == EF_OK);
        const uint64_t baseline_accounted = session_stats.accounted_bytes;
        task_desc_init(&desc, "reserved");
        desc.resource_bytes = 4000;
        CHECK(ef_scheduler_submit(scheduler, &desc, &task, &decision) == EF_OK);
        CHECK(ef_session_manager_get_stats(manager, &session_stats) == EF_OK);
        CHECK(session_stats.accounted_bytes >= baseline_accounted + 4000);
        task_status_init(&status);
        CHECK(ef_scheduler_task_wait(task, 5000000000ULL, &status) == EF_OK);
        CHECK(ef_session_manager_get_stats(manager, &session_stats) == EF_OK);
        CHECK(session_stats.accounted_bytes == baseline_accounted);
        CHECK(ef_scheduler_task_release(task) == EF_OK);

        ef_scheduler_stats_t stats = get_stats(scheduler);
        CHECK(stats.invalid_rejects >= 2);
        CHECK(stats.estimate_rejects >= 1);
        CHECK(stats.deadline_rejects >= 2);
        CHECK(stats.oversize_rejects >= 1);
        CHECK(stats.rejected_total >= 6);
        CHECK(stats.completed_total >= 3);
        CHECK(stats.queued_outcome_total >= 1);
        CHECK(stats.max_running_observed <= 1);
        CHECK(stats.max_service_ns >= 0);
        ef_scheduler_destroy(scheduler);

        // No session manager => no governor => resource request rejected conservatively.
        scheduler_config_init(&config, NULL, 1);
        CHECK(ef_scheduler_create(&config, &scheduler) == EF_OK);
        task_desc_init(&desc, "no-governor");
        desc.resource_bytes = 1;
        CHECK(ef_scheduler_submit(scheduler, &desc, &task, &decision) == EF_NOT_SUPPORTED);
        CHECK(decision.reason == EF_SCHEDULER_REASON_RESOURCE_UNAVAILABLE);
        ef_scheduler_destroy(scheduler);
    }
    PASS_CASE("scheduler_admission_reasons_and_budget");

    /* 3. Real TinyCNN session task through M5 workers -> M4 session execution. */
    {
        ef_scheduler_config_t config;
        scheduler_config_init(&config, manager, 2);
        ef_scheduler_t* scheduler = NULL;
        CHECK(ef_scheduler_create(&config, &scheduler) == EF_OK);
        ef_scheduler_task_desc_t desc;
        task_desc_init(&desc, "tinycnn-node");
        desc.task_class = EF_TASK_CLASS_INTERACTIVE;
        desc.priority = 5;
        desc.deadline_offset_ns = 5000000000ULL;
        desc.service_estimate_ns = 1000000;
        desc.estimate_confidence = 80;
        desc.resource_bytes = 1000;
        desc.policy_mode = EF_TASK_POLICY_STRICT;
        desc.session = session;
        desc.input = &input_desc;
        ef_scheduler_task_t* task = NULL;
        ef_scheduler_decision_t decision;
        CHECK(ef_scheduler_submit(scheduler, &desc, &task, &decision) == EF_OK && task != NULL);
        CHECK(decision.outcome == EF_SCHEDULER_OUTCOME_ADMIT);
        CHECK(decision.reason == EF_SCHEDULER_REASON_NONE);
        ef_scheduler_task_status_t status;
        task_status_init(&status);
        CHECK(ef_scheduler_task_wait(task, 10000000000ULL, &status) == EF_OK);
        CHECK(status.state == EF_TASK_STATE_COMPLETED);
        CHECK(status.result_status == EF_OK);
        CHECK(strcmp(status.request_id, "tinycnn-node") == 0);
        CHECK(status.task_class == EF_TASK_CLASS_INTERACTIVE);
        CHECK(status.priority == 5);
        ef_buf_t* output = NULL;
        CHECK(ef_scheduler_task_take_output(task, &output) == EF_OK && output != NULL);
        const void* view = NULL;
        size_t size = 0;
        CHECK(ef_buf_data(output, &view, &size) == EF_OK && size == output_bytes);
        double max_error = 0.0;
        CHECK(compare_output((const float*)view, expected, 10, &max_error));
        if (max_error > overall_max_error) overall_max_error = max_error;
        ef_buf_t* again = NULL;
        CHECK(ef_scheduler_task_take_output(task, &again) == EF_NOT_FOUND);
        CHECK(again == NULL);
        // Cancel after completion is an idempotent no-op; completion wins.
        CHECK(ef_scheduler_cancel(task) == EF_OK);
        task_status_init(&status);
        CHECK(ef_scheduler_task_status(task, &status) == EF_OK);
        CHECK(status.state == EF_TASK_STATE_COMPLETED);
        CHECK(ef_scheduler_task_release(task) == EF_OK);
        CHECK(ef_scheduler_cancel(task) == EF_INVALID_HANDLE);
        ef_scheduler_stats_t stats = get_stats(scheduler);
        CHECK(stats.completed_total == 1);
        CHECK(stats.max_running_observed <= 2);
        // Output remains valid after scheduler destruction and session close.
        ef_scheduler_destroy(scheduler);
        CHECK(ef_session_close(session) == EF_OK);
        CHECK(ef_session_release(session) == EF_OK);
        session = NULL;
        const void* second_view = NULL;
        size_t second_size = 0;
        CHECK(ef_buf_data(output, &second_view, &second_size) == EF_OK &&
              second_size == output_bytes &&
              memcmp(view, second_view, output_bytes) == 0);
        ef_buf_release(output);
        CHECK(ef_session_manager_shutdown(manager) == EF_OK);
        ef_session_manager_destroy(manager);
        manager = NULL;
    }
    PASS_CASE("scheduler_real_session_task_parity_ownership");

    /* 4. Stale task token after scheduler destroy and output ownership rules. */
    {
        ef_scheduler_config_t config;
        scheduler_config_init(&config, NULL, 1);
        ef_scheduler_t* scheduler = NULL;
        CHECK(ef_scheduler_create(&config, &scheduler) == EF_OK);
        ef_scheduler_task_desc_t desc;
        task_desc_init(&desc, "stale-task");
        ef_scheduler_task_t* task = NULL;
        ef_scheduler_decision_t decision;
        CHECK(ef_scheduler_submit(scheduler, &desc, &task, &decision) == EF_OK);
        ef_scheduler_task_status_t status;
        task_status_init(&status);
        CHECK(ef_scheduler_task_wait(task, 5000000000ULL, &status) == EF_OK);
        CHECK(status.state == EF_TASK_STATE_COMPLETED);
        ef_buf_t* no_output = NULL;
        CHECK(ef_scheduler_task_take_output(task, &no_output) == EF_NOT_FOUND &&
              no_output == NULL);
        ef_scheduler_destroy(scheduler);
        task_status_init(&status);
        CHECK(ef_scheduler_task_status(task, &status) == EF_INVALID_STATE);
        CHECK(ef_scheduler_task_wait(task, 0, &status) == EF_INVALID_STATE);
        CHECK(ef_scheduler_cancel(task) == EF_INVALID_STATE);
        CHECK(ef_scheduler_task_release(task) == EF_OK);
        CHECK(ef_scheduler_task_release(task) == EF_INVALID_HANDLE);
    }
    PASS_CASE("scheduler_stale_handle_and_output_rules");

    printf("M5_METRIC parity_max_abs_error %.9g\n", overall_max_error);

    if (manager != NULL) ef_session_manager_destroy(manager);
    ef_test_clear_runtime_provider();
    ef_trust_store_destroy(trust);
    ef_model_registry_destroy(registry);
    free(input_data);
    free(expected_raw);
    printf("M5 ABI OK: scheduler policy, bounded queues, admission, deadlines, cancellation, reservations passed\n");
    return 0;
}
