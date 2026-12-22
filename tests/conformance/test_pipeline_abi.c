/* M6 conformance — public C11 ABI only (core/include/edgeflow/*.h).
 *
 * Covers bounded typed graph compile/diagnostics, deterministic plan digest,
 * conditional branch/merge execution through the single M5 scheduler, predicate
 * and deadline failures, binding/preflight errors, and a real TinyCNN model
 * node executed by M5 workers through M4 session execution with golden parity.
 * Prints M6_CASE/M6_METRIC lines consumed by scripts/run_m6_pipeline_gate.py.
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

#define PASS_CASE(name) printf("M6_CASE %s PASS\n", name)
#define M6_ATOL 1e-5
#define M6_RTOL 1e-4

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
    memset(fact->capability_snapshot_key, 0, sizeof fact->capability_snapshot_key);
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

static void status_init(ef_pipeline_result_t* r, ef_pipeline_node_status_t* nodes,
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

static const ef_pipeline_node_status_t* find_node(const ef_pipeline_result_t* r,
                                                  uint32_t node_id) {
    for (uint32_t i = 0; i < r->node_status_count; ++i) {
        if (r->node_statuses[i].node_id == node_id) return &r->node_statuses[i];
    }
    return NULL;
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
        const double allowed = M6_ATOL + M6_RTOL * fabs(reference);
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

    double overall_max_error = 0.0;

    /* 1. Compile diagnostics, deterministic plan digest, model fact checks. */
    {
        const uint64_t dims24[2] = {1, 4};
        ef_pipeline_port_t in_port, out_port;
        port_init(&in_port, "in", 1, EF_DTYPE_FLOAT32, 2, dims24);
        port_init(&out_port, "out", 2, EF_DTYPE_FLOAT32, 2, dims24);
        ef_pipeline_node_t nodes[2];
        node_init(&nodes[0], 1, "scale", EF_PIPELINE_NODE_OP);
        nodes[0].op_name[0] = '\0';
        snprintf(nodes[0].op_name, sizeof nodes[0].op_name, "%s", "scale_bias");
        nodes[0].param_count = 2;
        nodes[0].params[0] = 2.0f;
        nodes[0].params[1] = 1.0f;
        ef_pipeline_port_t scale_ports[2] = {in_port, out_port};
        nodes[0].ports = scale_ports;
        nodes[0].port_count = 2;
        node_init(&nodes[1], 2, "id", EF_PIPELINE_NODE_OP);
        snprintf(nodes[1].op_name, sizeof nodes[1].op_name, "%s", "identity");
        nodes[1].param_count = 0;
        ef_pipeline_port_t id_ports[2];
        port_init(&id_ports[0], "in", 1, EF_DTYPE_FLOAT32, 2, dims24);
        port_init(&id_ports[1], "out", 2, EF_DTYPE_FLOAT32, 2, dims24);
        nodes[1].ports = id_ports;
        nodes[1].port_count = 2;
        ef_pipeline_edge_t edge;
        edge_init(&edge, 1, "out", 2, "in", EF_PIPELINE_EDGE_DATA, EF_PIPELINE_CONDITION_ALWAYS);
        ef_pipeline_graph_output_t output;
        output_init(&output, 2, "out");
        ef_pipeline_descriptor_t descriptor;
        descriptor_init(&descriptor, "abi.chain", 1);
        descriptor.nodes = nodes;
        descriptor.node_count = 2;
        descriptor.edges = &edge;
        descriptor.edge_count = 1;
        descriptor.outputs = &output;
        descriptor.output_count = 1;

        ef_pipeline_compile_inputs_t inputs;
        compile_inputs_init(&inputs);
        ef_pipeline_diagnostic_t diagnostic;
        memset(&diagnostic, 0, sizeof diagnostic);
        diagnostic.struct_size = sizeof diagnostic;
        diagnostic.struct_version = EF_PIPELINE_DIAGNOSTIC_VERSION;
        ef_pipeline_plan_t* plan = NULL;
        CHECK(ef_pipeline_compile(&descriptor, &inputs, &plan, &diagnostic) == EF_OK);
        CHECK(plan != NULL && diagnostic.code == EF_PIPELINE_DIAG_OK);
        char digest1[EF_MODEL_DIGEST_HEX + 1];
        char digest2[EF_MODEL_DIGEST_HEX + 1];
        CHECK(ef_pipeline_plan_digest(plan, digest1) == EF_OK);
        CHECK(strlen(digest1) == EF_MODEL_DIGEST_HEX);
        ef_pipeline_plan_t* plan2 = NULL;
        CHECK(ef_pipeline_compile(&descriptor, &inputs, &plan2, NULL) == EF_OK);
        CHECK(plan2 != NULL && ef_pipeline_plan_digest(plan2, digest2) == EF_OK);
        CHECK(strcmp(digest1, digest2) == 0);
        printf("M6_METRIC plan_digest %s\n", digest1);
        ef_pipeline_plan_destroy(plan2);
        CHECK(ef_pipeline_plan_digest(plan2, digest2) == EF_INVALID_HANDLE);
        ef_pipeline_plan_destroy(plan);

        // Schema version, cycle, duplicate node, unknown op, type mismatch.
        ef_pipeline_descriptor_t bad = descriptor;
        bad.schema_version = 2;
        CHECK(ef_pipeline_compile(&bad, &inputs, &plan, &diagnostic) == EF_NOT_SUPPORTED);
        CHECK(plan == NULL && diagnostic.code == EF_PIPELINE_DIAG_UNKNOWN_SCHEMA);

        ef_pipeline_edge_t cycle_edge;
        edge_init(&cycle_edge, 2, "out", 1, "in", EF_PIPELINE_EDGE_DATA,
                  EF_PIPELINE_CONDITION_ALWAYS);
        ef_pipeline_edge_t cycle_edges[2] = {edge, cycle_edge};
        bad = descriptor;
        bad.edges = cycle_edges;
        bad.edge_count = 2;
        CHECK(ef_pipeline_compile(&bad, &inputs, &plan, &diagnostic) == EF_INVALID_ARGUMENT);
        CHECK(diagnostic.code == EF_PIPELINE_DIAG_CYCLE);
        CHECK(strstr(diagnostic.cycle_witness, "->") != NULL);

        ef_pipeline_node_t dup_nodes[3] = {nodes[0], nodes[1], nodes[1]};
        bad = descriptor;
        bad.nodes = dup_nodes;
        bad.node_count = 3;
        CHECK(ef_pipeline_compile(&bad, &inputs, &plan, &diagnostic) == EF_INVALID_ARGUMENT);
        CHECK(diagnostic.code == EF_PIPELINE_DIAG_DUPLICATE_NODE);

        ef_pipeline_node_t bad_op_nodes[2] = {nodes[0], nodes[1]};
        snprintf(bad_op_nodes[1].op_name, sizeof bad_op_nodes[1].op_name, "%s", "shell_exec");
        bad = descriptor;
        bad.nodes = bad_op_nodes;
        CHECK(ef_pipeline_compile(&bad, &inputs, &plan, &diagnostic) == EF_NOT_SUPPORTED);
        CHECK(diagnostic.code == EF_PIPELINE_DIAG_UNSUPPORTED_OPERATION);

        ef_pipeline_port_t wrong_ports[2];
        port_init(&wrong_ports[0], "in", 1, EF_DTYPE_INT32, 2, dims24);
        port_init(&wrong_ports[1], "out", 2, EF_DTYPE_INT32, 2, dims24);
        ef_pipeline_node_t type_nodes[2] = {nodes[0], nodes[1]};
        type_nodes[1].ports = wrong_ports;
        bad = descriptor;
        bad.nodes = type_nodes;
        CHECK(ef_pipeline_compile(&bad, &inputs, &plan, &diagnostic) == EF_INVALID_ARGUMENT);
        CHECK(diagnostic.code == EF_PIPELINE_DIAG_TYPE_MISMATCH);

        // Model pin + trusted/compatible/stale facts.
        char model_digest[EF_MODEL_DIGEST_HEX + 1];
        memset(model_digest, 'a', EF_MODEL_DIGEST_HEX);
        model_digest[EF_MODEL_DIGEST_HEX] = '\0';
        ef_pipeline_node_t model_node;
        node_init(&model_node, 1, "model", EF_PIPELINE_NODE_MODEL);
        snprintf(model_node.model_id, sizeof model_node.model_id, "%s", "tinycnn");
        model_node.model_version = 1;
        snprintf(model_node.variant, sizeof model_node.variant, "%s", "fp32");
        snprintf(model_node.manifest_digest, sizeof model_node.manifest_digest, "%s",
                 model_digest);
        ef_pipeline_port_t model_ports[2];
        port_init(&model_ports[0], "in", 1, EF_DTYPE_FLOAT32, 2, dims24);
        port_init(&model_ports[1], "out", 2, EF_DTYPE_FLOAT32, 2, dims24);
        model_node.ports = model_ports;
        model_node.port_count = 2;
        ef_pipeline_graph_output_t model_output;
        output_init(&model_output, 1, "out");
        ef_pipeline_descriptor_t model_desc;
        descriptor_init(&model_desc, "abi.model", 1);
        model_desc.nodes = &model_node;
        model_desc.node_count = 1;
        model_desc.outputs = &model_output;
        model_desc.output_count = 1;

        ef_pipeline_model_fact_t fact;
        fact_init(&fact, "tinycnn", model_digest);
        ef_pipeline_compile_inputs_t model_inputs;
        compile_inputs_init(&model_inputs);
        model_inputs.model_facts = &fact;
        model_inputs.model_fact_count = 1;
        CHECK(ef_pipeline_compile(&model_desc, &model_inputs, &plan, &diagnostic) == EF_OK);
        CHECK(plan != NULL);
        ef_pipeline_plan_destroy(plan);

        fact.trusted = 0;
        CHECK(ef_pipeline_compile(&model_desc, &model_inputs, &plan, &diagnostic) ==
              EF_UNTRUSTED);
        CHECK(diagnostic.code == EF_PIPELINE_DIAG_MODEL_NOT_TRUSTED);
        fact_init(&fact, "tinycnn", model_digest);
        fact.compatible = 0;
        CHECK(ef_pipeline_compile(&model_desc, &model_inputs, &plan, &diagnostic) ==
              EF_NOT_SUPPORTED);
        CHECK(diagnostic.code == EF_PIPELINE_DIAG_MODEL_INCOMPATIBLE);
        fact_init(&fact, "tinycnn", model_digest);
        fact.stale = 1;
        CHECK(ef_pipeline_compile(&model_desc, &model_inputs, &plan, &diagnostic) == EF_STALE);
        CHECK(diagnostic.code == EF_PIPELINE_DIAG_MODEL_STALE);
        fact_init(&fact, "tinycnn", model_digest);
        fact.manifest_digest[0] = 'f';
        CHECK(ef_pipeline_compile(&model_desc, &model_inputs, &plan, &diagnostic) ==
              EF_INVALID_ARGUMENT);
        CHECK(diagnostic.code == EF_PIPELINE_DIAG_MODEL_PIN_INVALID);

        // Resource over-bound.
        ef_pipeline_node_t heavy_node = nodes[0];
        heavy_node.resource_estimate_bytes = 20000000;
        bad = descriptor;
        bad.nodes = &heavy_node;
        bad.node_count = 1;
        bad.edges = NULL;
        bad.edge_count = 0;
        bad.outputs = &output;
        output_init(&output, 1, "out");
        CHECK(ef_pipeline_compile(&bad, &inputs, &plan, &diagnostic) == EF_QUOTA);
        CHECK(diagnostic.code == EF_PIPELINE_DIAG_RESOURCE_OVER_BOUND);
    }
    PASS_CASE("pipeline_compile_diagnostics_and_plan_digest");

    /* 2. Conditional branch/merge execution through M5, predicate failure and
     * pre-expired deadline. */
    {
        const uint64_t dims1[1] = {1};
        const uint64_t dims22[2] = {1, 2};
        ef_pipeline_port_t cond_in_port, cond_out_port;
        port_init(&cond_in_port, "cond", 1, EF_DTYPE_INT32, 1, dims1);
        port_init(&cond_out_port, "cond_out", 2, EF_DTYPE_INT32, 1, dims1);
        ef_pipeline_node_t cond_node;
        node_init(&cond_node, 1, "cond", EF_PIPELINE_NODE_OP);
        snprintf(cond_node.op_name, sizeof cond_node.op_name, "%s", "identity");
        ef_pipeline_port_t cond_ports[2] = {cond_in_port, cond_out_port};
        cond_node.ports = cond_ports;
        cond_node.port_count = 2;

        ef_pipeline_port_t data_in, data_out;
        port_init(&data_in, "in", 1, EF_DTYPE_FLOAT32, 2, dims22);
        port_init(&data_out, "out", 2, EF_DTYPE_FLOAT32, 2, dims22);
        ef_pipeline_node_t branch_true, branch_false;
        node_init(&branch_true, 2, "true", EF_PIPELINE_NODE_OP);
        snprintf(branch_true.op_name, sizeof branch_true.op_name, "%s", "identity");
        ef_pipeline_port_t btrue_ports[2] = {data_in, data_out};
        branch_true.ports = btrue_ports;
        branch_true.port_count = 2;
        node_init(&branch_false, 3, "false", EF_PIPELINE_NODE_OP);
        snprintf(branch_false.op_name, sizeof branch_false.op_name, "%s", "identity");
        ef_pipeline_port_t bfalse_ports[2] = {data_in, data_out};
        branch_false.ports = bfalse_ports;
        branch_false.port_count = 2;

        ef_pipeline_node_t merge;
        node_init(&merge, 4, "merge", EF_PIPELINE_NODE_AGGREGATE);
        merge.aggregation_policy = EF_PIPELINE_AGGREGATION_ALLOW_SKIPPED;
        snprintf(merge.op_name, sizeof merge.op_name, "%s", "sum");
        ef_pipeline_port_t merge_in_a, merge_in_b;
        port_init(&merge_in_a, "a", 1, EF_DTYPE_FLOAT32, 2, dims22);
        port_init(&merge_in_b, "b", 1, EF_DTYPE_FLOAT32, 2, dims22);
        ef_pipeline_port_t merge_out;
        port_init(&merge_out, "out", 2, EF_DTYPE_FLOAT32, 2, dims22);
        ef_pipeline_port_t merge_ports[3] = {merge_in_a, merge_in_b, merge_out};
        merge.ports = merge_ports;
        merge.port_count = 3;

        ef_pipeline_node_t nodes[4] = {cond_node, branch_true, branch_false, merge};
        ef_pipeline_edge_t edges[4];
        edge_init(&edges[0], 1, "cond_out", 2, "", EF_PIPELINE_EDGE_CONDITION,
                  EF_PIPELINE_CONDITION_TRUE);
        edge_init(&edges[1], 1, "cond_out", 3, "", EF_PIPELINE_EDGE_CONDITION,
                  EF_PIPELINE_CONDITION_FALSE);
        edge_init(&edges[2], 2, "out", 4, "a", EF_PIPELINE_EDGE_DATA,
                  EF_PIPELINE_CONDITION_ALWAYS);
        edge_init(&edges[3], 3, "out", 4, "b", EF_PIPELINE_EDGE_DATA,
                  EF_PIPELINE_CONDITION_ALWAYS);
        ef_pipeline_graph_output_t output;
        output_init(&output, 4, "out");
        ef_pipeline_descriptor_t descriptor;
        descriptor_init(&descriptor, "abi.conditional", 1);
        descriptor.nodes = nodes;
        descriptor.node_count = 4;
        descriptor.edges = edges;
        descriptor.edge_count = 4;
        descriptor.outputs = &output;
        descriptor.output_count = 1;

        ef_pipeline_compile_inputs_t inputs;
        compile_inputs_init(&inputs);
        ef_pipeline_plan_t* plan = NULL;
        ef_pipeline_diagnostic_t diagnostic;
        memset(&diagnostic, 0, sizeof diagnostic);
        diagnostic.struct_size = sizeof diagnostic;
        diagnostic.struct_version = EF_PIPELINE_DIAGNOSTIC_VERSION;
        CHECK(ef_pipeline_compile(&descriptor, &inputs, &plan, &diagnostic) == EF_OK &&
              plan != NULL);

        ef_scheduler_config_t scheduler_config;
        scheduler_config_init(&scheduler_config, NULL);
        ef_scheduler_t* scheduler = NULL;
        CHECK(ef_scheduler_create(&scheduler_config, &scheduler) == EF_OK && scheduler != NULL);

        ef_tensor_desc_t cond_desc_in, a_desc_in, b_desc_in, bad_cond_desc;
        memset(&cond_desc_in, 0, sizeof cond_desc_in);
        memset(&a_desc_in, 0, sizeof a_desc_in);
        memset(&b_desc_in, 0, sizeof b_desc_in);
        memset(&bad_cond_desc, 0, sizeof bad_cond_desc);
        const int32_t cond_true = 1;
        const int32_t cond_false = 0;
        const int32_t cond_invalid = 2;
        const float a_values[2] = {3.0f, 4.0f};
        const float b_values[2] = {9.0f, 8.0f};
        cond_desc_in.struct_size = sizeof cond_desc_in;
        cond_desc_in.struct_version = EF_TENSOR_DESC_VERSION;
        cond_desc_in.dtype = EF_DTYPE_INT32;
        cond_desc_in.rank = 1;
        cond_desc_in.shape[0] = 1;
        cond_desc_in.data = &cond_true;
        cond_desc_in.data_size = sizeof(int32_t);
        a_desc_in = cond_desc_in;
        a_desc_in.dtype = EF_DTYPE_FLOAT32;
        a_desc_in.rank = 2;
        a_desc_in.shape[0] = 1;
        a_desc_in.shape[1] = 2;
        a_desc_in.data = a_values;
        a_desc_in.data_size = sizeof(a_values);
        b_desc_in = a_desc_in;
        b_desc_in.data = b_values;
        b_desc_in.data_size = sizeof(b_values);
        bad_cond_desc = cond_desc_in;
        bad_cond_desc.data = &cond_invalid;

        ef_pipeline_node_status_t node_statuses[4];
        ef_buf_t* outputs[1] = {NULL};
        ef_pipeline_result_t result;
        ef_pipeline_run_options_t run_options;
        ef_pipeline_input_binding_t bindings[3];
        memset(bindings, 0, sizeof bindings);
        for (int i = 0; i < 3; ++i) {
            bindings[i].struct_size = sizeof bindings[i];
            bindings[i].struct_version = EF_PIPELINE_INPUT_BINDING_VERSION;
        }
        bindings[0].node_id = 1;
        snprintf(bindings[0].port_id, sizeof bindings[0].port_id, "%s", "cond");
        bindings[0].input = &cond_desc_in;
        bindings[1].node_id = 2;
        snprintf(bindings[1].port_id, sizeof bindings[1].port_id, "%s", "in");
        bindings[1].input = &a_desc_in;
        bindings[2].node_id = 3;
        snprintf(bindings[2].port_id, sizeof bindings[2].port_id, "%s", "in");
        bindings[2].input = &b_desc_in;

        run_options_init(&run_options, scheduler);
        run_options.inputs = bindings;
        run_options.input_count = 3;
        status_init(&result, node_statuses, 4, outputs, 1);
        CHECK(ef_pipeline_run(plan, &run_options, &result) == EF_OK);
        CHECK(result.run_status == EF_PIPELINE_RUN_COMPLETED);
        const void* view = NULL;
        size_t size = 0;
        CHECK(outputs[0] != NULL && ef_buf_data(outputs[0], &view, &size) == EF_OK &&
              size == 2 * sizeof(float));
        const float* values = (const float*)view;
        CHECK(values[0] == 3.0f && values[1] == 4.0f);
        const ef_pipeline_node_status_t* skipped = find_node(&result, 3);
        CHECK(skipped != NULL && skipped->state == EF_PIPELINE_NODE_SKIPPED);
        const ef_pipeline_node_status_t* merged = find_node(&result, 4);
        CHECK(merged != NULL && merged->state == EF_PIPELINE_NODE_SUCCEEDED);
        ef_buf_release(outputs[0]);

        // False branch selected.
        bindings[0].input = &cond_desc_in;
        cond_desc_in.data = &cond_false; // borrowed input updated before run
        run_options.inputs = bindings;
        outputs[0] = NULL;
        status_init(&result, node_statuses, 4, outputs, 1);
        CHECK(ef_pipeline_run(plan, &run_options, &result) == EF_OK);
        CHECK(outputs[0] != NULL && ef_buf_data(outputs[0], &view, &size) == EF_OK);
        values = (const float*)view;
        CHECK(values[0] == 9.0f && values[1] == 8.0f);
        const ef_pipeline_node_status_t* skipped_true = find_node(&result, 2);
        CHECK(skipped_true != NULL && skipped_true->state == EF_PIPELINE_NODE_SKIPPED);
        ef_buf_release(outputs[0]);

        // Predicate type error -> FAILED, no output.
        cond_desc_in.data = &cond_invalid;
        outputs[0] = NULL;
        status_init(&result, node_statuses, 4, outputs, 1);
        CHECK(ef_pipeline_run(plan, &run_options, &result) == EF_INVALID_ARGUMENT);
        CHECK(result.run_status == EF_PIPELINE_RUN_FAILED);
        CHECK(outputs[0] == NULL);
        const ef_pipeline_node_status_t* failed = find_node(&result, 2);
        CHECK(failed != NULL && failed->state == EF_PIPELINE_NODE_FAILED);
        cond_desc_in.data = &cond_true;

        // Pre-expired deadline -> no nodes run, explicit DEADLINE_EXCEEDED.
        run_options.deadline_offset_ns = 1;
        outputs[0] = NULL;
        status_init(&result, node_statuses, 4, outputs, 1);
        CHECK(ef_pipeline_run(plan, &run_options, &result) == EF_TIMEOUT);
        CHECK(result.run_status == EF_PIPELINE_RUN_DEADLINE_EXCEEDED);
        CHECK(outputs[0] == NULL);
        run_options.deadline_offset_ns = 0;

        // Binding validation errors fail before scheduling.
        run_options.input_count = 2;
        status_init(&result, node_statuses, 4, outputs, 1);
        CHECK(ef_pipeline_run(plan, &run_options, &result) == EF_INVALID_ARGUMENT);
        run_options.input_count = 3;
        run_options.scheduler = NULL;
        status_init(&result, node_statuses, 4, outputs, 1);
        CHECK(ef_pipeline_run(plan, &run_options, &result) == EF_INVALID_ARGUMENT);
        run_options.scheduler = scheduler;
        status_init(&result, node_statuses, 1, outputs, 1);
        CHECK(ef_pipeline_run(plan, &run_options, &result) == EF_INVALID_ARGUMENT);

        ef_pipeline_plan_destroy(plan);
        ef_scheduler_destroy(scheduler);
    }
    PASS_CASE("pipeline_conditional_run_deadline_and_errors");

    /* 3. Real TinyCNN model node through M5 -> M4 session execution. */
    {
        char base[400];
        const char* parent = getenv("TMPDIR");
        if (parent == NULL || parent[0] == '\0') parent = "/tmp";
        snprintf(base, sizeof base, "%s/m6-pipeline-XXXXXX", parent);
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

        // Graph: TinyCNN model node -> scale_bias op node (x*2 + 1).
        const uint64_t image_dims[4] = {1, 3, 32, 32};
        const uint64_t logits_dims[2] = {1, 10};
        ef_pipeline_port_t image_port, logits_port, op_in_port, op_out_port;
        port_init(&image_port, "image", 1, EF_DTYPE_FLOAT32, 4, image_dims);
        port_init(&logits_port, "logits", 2, EF_DTYPE_FLOAT32, 2, logits_dims);
        port_init(&op_in_port, "in", 1, EF_DTYPE_FLOAT32, 2, logits_dims);
        port_init(&op_out_port, "out", 2, EF_DTYPE_FLOAT32, 2, logits_dims);
        ef_pipeline_node_t nodes[2];
        node_init(&nodes[0], 1, "tinycnn", EF_PIPELINE_NODE_MODEL);
        snprintf(nodes[0].model_id, sizeof nodes[0].model_id, "%s", "tinycnn");
        nodes[0].model_version = 1;
        snprintf(nodes[0].variant, sizeof nodes[0].variant, "%s", "fp32");
        snprintf(nodes[0].manifest_digest, sizeof nodes[0].manifest_digest, "%s",
                 record.manifest_digest);
        ef_pipeline_port_t model_ports[2] = {image_port, logits_port};
        nodes[0].ports = model_ports;
        nodes[0].port_count = 2;
        node_init(&nodes[1], 2, "post", EF_PIPELINE_NODE_OP);
        snprintf(nodes[1].op_name, sizeof nodes[1].op_name, "%s", "scale_bias");
        nodes[1].param_count = 2;
        nodes[1].params[0] = 2.0f;
        nodes[1].params[1] = 1.0f;
        ef_pipeline_port_t op_ports[2] = {op_in_port, op_out_port};
        nodes[1].ports = op_ports;
        nodes[1].port_count = 2;
        ef_pipeline_edge_t edge;
        edge_init(&edge, 1, "logits", 2, "in", EF_PIPELINE_EDGE_DATA,
                  EF_PIPELINE_CONDITION_ALWAYS);
        ef_pipeline_graph_output_t output;
        output_init(&output, 2, "out");
        ef_pipeline_descriptor_t descriptor;
        descriptor_init(&descriptor, "abi.tinycnn-graph", 1);
        descriptor.nodes = nodes;
        descriptor.node_count = 2;
        descriptor.edges = &edge;
        descriptor.edge_count = 1;
        descriptor.outputs = &output;
        descriptor.output_count = 1;

        ef_pipeline_model_fact_t fact;
        fact_init(&fact, "tinycnn", record.manifest_digest);
        snprintf(fact.runtime_id, sizeof fact.runtime_id, "%s", caps.runtime_id);
        snprintf(fact.runtime_version, sizeof fact.runtime_version, "%s", caps.runtime_version);
        snprintf(fact.runtime_build_id, sizeof fact.runtime_build_id, "%s", caps.build_id);
        snprintf(fact.capability_snapshot_key, sizeof fact.capability_snapshot_key, "%s",
                 caps.snapshot_key);
        ef_pipeline_compile_inputs_t compile_inputs;
        compile_inputs_init(&compile_inputs);
        compile_inputs.capabilities = &caps;
        compile_inputs.model_facts = &fact;
        compile_inputs.model_fact_count = 1;
        ef_pipeline_diagnostic_t diagnostic;
        memset(&diagnostic, 0, sizeof diagnostic);
        diagnostic.struct_size = sizeof diagnostic;
        diagnostic.struct_version = EF_PIPELINE_DIAGNOSTIC_VERSION;
        ef_pipeline_plan_t* plan = NULL;
        CHECK(ef_pipeline_compile(&descriptor, &compile_inputs, &plan, &diagnostic) == EF_OK &&
              plan != NULL);

        ef_scheduler_config_t scheduler_config;
        scheduler_config_init(&scheduler_config, manager);
        ef_scheduler_t* scheduler = NULL;
        CHECK(ef_scheduler_create(&scheduler_config, &scheduler) == EF_OK);

        // Missing session binding fails before scheduling.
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

        ef_pipeline_input_binding_t input_binding;
        memset(&input_binding, 0, sizeof input_binding);
        input_binding.struct_size = sizeof input_binding;
        input_binding.struct_version = EF_PIPELINE_INPUT_BINDING_VERSION;
        input_binding.node_id = 1;
        snprintf(input_binding.port_id, sizeof input_binding.port_id, "%s", "image");
        input_binding.input = &tiny_input;

        ef_pipeline_node_status_t node_statuses[2];
        ef_buf_t* outputs[1] = {NULL};
        ef_pipeline_result_t result;
        ef_pipeline_run_options_t run_options;
        run_options_init(&run_options, scheduler);
        run_options.inputs = &input_binding;
        run_options.input_count = 1;
        run_options.session_count = 0;
        status_init(&result, node_statuses, 2, outputs, 1);
        CHECK(ef_pipeline_run(plan, &run_options, &result) == EF_NOT_FOUND);
        CHECK(result.run_status == 0);

        run_options.sessions = &session_binding;
        run_options.session_count = 1;
        status_init(&result, node_statuses, 2, outputs, 1);
        CHECK(ef_pipeline_run(plan, &run_options, &result) == EF_OK);
        CHECK(result.run_status == EF_PIPELINE_RUN_COMPLETED);
        CHECK(result.result_status == EF_OK);
        CHECK(outputs[0] != NULL);
        const void* view = NULL;
        size_t size = 0;
        CHECK(ef_buf_data(outputs[0], &view, &size) == EF_OK && size == output_bytes);
        const float* actual = (const float*)view;
        float expected_scaled[10];
        for (int i = 0; i < 10; ++i) expected_scaled[i] = expected[i] * 2.0f + 1.0f;
        double max_error = 0.0;
        CHECK(compare_output(actual, expected_scaled, 10, &max_error));
        if (max_error > overall_max_error) overall_max_error = max_error;
        const ef_pipeline_node_status_t* model_status = find_node(&result, 1);
        const ef_pipeline_node_status_t* op_status = find_node(&result, 2);
        CHECK(model_status != NULL && model_status->state == EF_PIPELINE_NODE_SUCCEEDED);
        CHECK(op_status != NULL && op_status->state == EF_PIPELINE_NODE_SUCCEEDED);
        CHECK(result.node_status_count == 2);
        printf("M6_METRIC tinycnn_graph_plan_digest %s\n", result.plan_digest);

        // Output remains valid after plan/scheduler/session teardown until
        // caller releases it.
        ef_pipeline_plan_destroy(plan);
        ef_scheduler_destroy(scheduler);
        CHECK(ef_session_close(session) == EF_OK);
        CHECK(ef_session_release(session) == EF_OK);
        const void* view_after = NULL;
        size_t size_after = 0;
        CHECK(ef_buf_data(outputs[0], &view_after, &size_after) == EF_OK &&
              size_after == output_bytes && memcmp(view, view_after, output_bytes) == 0);
        ef_buf_release(outputs[0]);
        CHECK(ef_session_manager_shutdown(manager) == EF_OK);
        ef_session_manager_destroy(manager);
        ef_test_clear_runtime_provider();
        ef_trust_store_destroy(trust);
        ef_model_registry_destroy(registry);
    }
    PASS_CASE("pipeline_real_tinycnn_model_node_through_m5");

    printf("M6_METRIC parity_max_abs_error %.9g\n", overall_max_error);
    free(input_data);
    free(expected_raw);
    printf("M6 ABI OK: pipeline schema/compile, conditional/merge/failure/deadline, M5-executed TinyCNN graph passed\n");
    return 0;
}
