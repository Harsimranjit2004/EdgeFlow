#ifndef EDGEFLOW_EF_PIPELINE_H
#define EDGEFLOW_EF_PIPELINE_H

#include "ef_export.h"
#include "ef_model.h"
#include "ef_runtime.h"
#include "ef_scheduler.h"
#include "ef_session.h"
#include "ef_status.h"
#include "ef_types.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* M6 — Model-Call DAG (ADR-0023).
 *
 * Narrow, versioned, bounded typed graph of model invocation nodes, allowlisted
 * pure operations and deterministic aggregation. No arbitrary executable code
 * or dynamic operation registration is accepted. Compilation validates the
 * graph against pinned model facts and an optional current M3 capability
 * snapshot and emits an immutable plan; it never loads models, opens sessions,
 * reserves memory or submits M5 tasks. Execution submits every node task to the
 * one caller-provided global M5 scheduler on the coordinator (caller) thread;
 * M6 creates no threads or worker pools.
 */

#define EF_PIPELINE_SCHEMA_VERSION 1u
#define EF_PIPELINE_DESCRIPTOR_VERSION 1u
#define EF_PIPELINE_NODE_VERSION 1u
#define EF_PIPELINE_PORT_VERSION 1u
#define EF_PIPELINE_EDGE_VERSION 1u
#define EF_PIPELINE_OUTPUT_VERSION 1u
#define EF_PIPELINE_MODEL_FACT_VERSION 1u
#define EF_PIPELINE_COMPILE_INPUTS_VERSION 1u
#define EF_PIPELINE_DIAGNOSTIC_VERSION 1u
#define EF_PIPELINE_RUN_OPTIONS_VERSION 1u
#define EF_PIPELINE_RESULT_VERSION 1u
#define EF_PIPELINE_NODE_STATUS_VERSION 1u
#define EF_PIPELINE_PROTOCOL_VERSION 1u
#define EF_PIPELINE_INPUT_BINDING_VERSION 1u
#define EF_PIPELINE_SESSION_BINDING_VERSION 1u

#define EF_PIPELINE_MAX_NODES 64u
#define EF_PIPELINE_MAX_EDGES 256u
#define EF_PIPELINE_MAX_PORTS_PER_NODE 8u
#define EF_PIPELINE_MAX_TOTAL_PORTS 256u
#define EF_PIPELINE_MAX_OUTPUTS 16u
#define EF_PIPELINE_MAX_METADATA_BYTES 4096u
#define EF_PIPELINE_MAX_PARAMS 4u
#define EF_PIPELINE_MAX_INPUT_BINDINGS 256u
#define EF_PIPELINE_MAX_SESSION_BINDINGS 64u
#define EF_PIPELINE_MAX_LIVE_VALUES_DEFAULT 128u
#define EF_PIPELINE_DEFAULT_MAX_LIVE_INTERMEDIATE_BYTES (64ull * 1024ull * 1024ull)
#define EF_PIPELINE_ID_MAX 64u
#define EF_PIPELINE_NAME_MAX 32u
#define EF_PIPELINE_PORT_ID_MAX 32u
#define EF_PIPELINE_OP_NAME_MAX 32u
#define EF_PIPELINE_DETAIL_MAX 160u

typedef struct ef_pipeline_plan ef_pipeline_plan_t;

typedef int32_t ef_pipeline_node_kind_t;
enum {
    EF_PIPELINE_NODE_MODEL = 1,
    EF_PIPELINE_NODE_OP = 2,
    EF_PIPELINE_NODE_AGGREGATE = 3
};

typedef int32_t ef_pipeline_edge_kind_t;
enum {
    EF_PIPELINE_EDGE_DATA = 1,
    EF_PIPELINE_EDGE_CONDITION = 2
};

typedef int32_t ef_pipeline_condition_t;
enum {
    EF_PIPELINE_CONDITION_ALWAYS = 0,
    EF_PIPELINE_CONDITION_TRUE = 1,
    EF_PIPELINE_CONDITION_FALSE = 2
};

typedef int32_t ef_pipeline_failure_policy_t;
enum {
    EF_PIPELINE_FAILURE_INHERIT = 0,
    EF_PIPELINE_FAILURE_FAIL_FAST = 1,
    EF_PIPELINE_FAILURE_ALLOW_INDEPENDENT = 2,
    EF_PIPELINE_FAILURE_TOLERATE = 3
};

typedef int32_t ef_pipeline_aggregation_policy_t;
enum {
    EF_PIPELINE_AGGREGATION_NONE = 0,
    EF_PIPELINE_AGGREGATION_REQUIRE_ALL = 1,
    EF_PIPELINE_AGGREGATION_ALLOW_SKIPPED = 2
};

typedef int32_t ef_pipeline_node_state_t;
enum {
    EF_PIPELINE_NODE_SUCCEEDED = 1,
    EF_PIPELINE_NODE_FAILED = 2,
    EF_PIPELINE_NODE_CANCELLED = 3,
    EF_PIPELINE_NODE_SKIPPED = 4
};

typedef int32_t ef_pipeline_run_status_t;
enum {
    EF_PIPELINE_RUN_COMPLETED = 1,
    EF_PIPELINE_RUN_PARTIAL_SUCCESS = 2,
    EF_PIPELINE_RUN_FAILED = 3,
    EF_PIPELINE_RUN_CANCELLED = 4,
    EF_PIPELINE_RUN_DEADLINE_EXCEEDED = 5,
    EF_PIPELINE_RUN_SKIPPED = 6
};

typedef int32_t ef_pipeline_diagnostic_code_t;
enum {
    EF_PIPELINE_DIAG_OK = 0,
    EF_PIPELINE_DIAG_UNKNOWN_SCHEMA = 1,
    EF_PIPELINE_DIAG_INVALID_DESCRIPTOR = 2,
    EF_PIPELINE_DIAG_OVERSIZED_GRAPH = 3,
    EF_PIPELINE_DIAG_DUPLICATE_NODE = 4,
    EF_PIPELINE_DIAG_DUPLICATE_PORT = 5,
    EF_PIPELINE_DIAG_MISSING_REFERENCE = 6,
    EF_PIPELINE_DIAG_DUPLICATE_EDGE = 7,
    EF_PIPELINE_DIAG_CYCLE = 8,
    EF_PIPELINE_DIAG_TYPE_MISMATCH = 9,
    EF_PIPELINE_DIAG_SHAPE_MISMATCH = 10,
    EF_PIPELINE_DIAG_UNSUPPORTED_NODE_KIND = 11,
    EF_PIPELINE_DIAG_UNSUPPORTED_OPERATION = 12,
    EF_PIPELINE_DIAG_INVALID_CONDITION = 13,
    EF_PIPELINE_DIAG_MODEL_PIN_INVALID = 14,
    EF_PIPELINE_DIAG_MODEL_NOT_TRUSTED = 15,
    EF_PIPELINE_DIAG_MODEL_INCOMPATIBLE = 16,
    EF_PIPELINE_DIAG_MODEL_STALE = 17,
    EF_PIPELINE_DIAG_RESOURCE_OVER_BOUND = 18,
    EF_PIPELINE_DIAG_OUTPUT_INVALID = 19,
    EF_PIPELINE_DIAG_UNREACHABLE_NODE = 20,
    EF_PIPELINE_DIAG_INPUT_BINDING = 21,
    EF_PIPELINE_DIAG_SESSION_BINDING = 22,
    EF_PIPELINE_DIAG_INTERNAL = 23
};

typedef struct ef_pipeline_port {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_PIPELINE_PORT_VERSION */
    char port_id[EF_PIPELINE_PORT_ID_MAX + 1];
    uint32_t direction; /* 1 = input, 2 = output */
    ef_dtype_t dtype; /* FLOAT32 or INT32 (or BOOL for declared contracts where supported) */
    uint32_t rank; /* 1..EF_MAX_TENSOR_RANK, static shape */
    uint64_t dims[EF_MAX_TENSOR_RANK];
    uint32_t flags; /* must be 0 */
} ef_pipeline_port_t;

typedef struct ef_pipeline_edge {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_PIPELINE_EDGE_VERSION */
    uint32_t from_node;
    char from_port[EF_PIPELINE_PORT_ID_MAX + 1];
    uint32_t to_node;
    char to_port[EF_PIPELINE_PORT_ID_MAX + 1]; /* ignored/empty for CONDITION edges */
    ef_pipeline_edge_kind_t kind; /* DATA or CONDITION */
    ef_pipeline_condition_t condition; /* ALWAYS for DATA; TRUE/FALSE for CONDITION */
    uint32_t flags; /* must be 0 */
} ef_pipeline_edge_t;

typedef struct ef_pipeline_node {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_PIPELINE_NODE_VERSION */
    uint32_t node_id; /* nonzero unique stable ID */
    char name[EF_PIPELINE_NAME_MAX + 1];
    ef_pipeline_node_kind_t kind; /* MODEL, OP, AGGREGATE */
    ef_pipeline_failure_policy_t failure_policy; /* 0 = inherit graph */
    ef_pipeline_aggregation_policy_t aggregation_policy; /* AGGREGATE only; NONE otherwise */
    ef_task_class_t task_class; /* inherited by M5 task */
    int32_t priority; /* 0..31 inherited by M5 task */
    uint64_t deadline_offset_ns; /* 0 = inherit run deadline; else node cap */
    uint64_t resource_estimate_bytes; /* accounted estimate, reserved via M5/M4 */
    char model_id[EF_MODEL_ID_MAX + 1];
    uint64_t model_version;
    char variant[EF_MODEL_VARIANT_MAX + 1];
    char manifest_digest[EF_MODEL_DIGEST_HEX + 1];
    char op_name[EF_PIPELINE_OP_NAME_MAX + 1]; /* allowlisted: identity, scale_bias, sum */
    float params[EF_PIPELINE_MAX_PARAMS];
    uint32_t param_count;
    const ef_pipeline_port_t* ports;
    uint32_t port_count;
    uint32_t flags; /* must be 0 */
} ef_pipeline_node_t;

typedef struct ef_pipeline_graph_output {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_PIPELINE_OUTPUT_VERSION */
    uint32_t node_id;
    char port_id[EF_PIPELINE_PORT_ID_MAX + 1];
    uint32_t flags; /* must be 0 */
} ef_pipeline_graph_output_t;

typedef struct ef_pipeline_descriptor {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_PIPELINE_DESCRIPTOR_VERSION */
    char pipeline_id[EF_PIPELINE_ID_MAX + 1];
    uint64_t pipeline_version; /* immutable pipeline identity/version */
    uint32_t schema_version; /* EF_PIPELINE_SCHEMA_VERSION */
    ef_pipeline_failure_policy_t failure_policy; /* graph default */
    uint32_t flags; /* must be 0 */
    const ef_pipeline_node_t* nodes;
    uint32_t node_count;
    const ef_pipeline_edge_t* edges;
    uint32_t edge_count;
    const ef_pipeline_graph_output_t* outputs;
    uint32_t output_count;
    const void* metadata; /* opaque hashed metadata; <= EF_PIPELINE_MAX_METADATA_BYTES */
    uint64_t metadata_size;
} ef_pipeline_descriptor_t;

/* Pinned model facts supplied by the caller from M1/M2/M3 (trusted and
 * compatible exact model/version/variant/digest + runtime resolution + current
 * capability snapshot key). Compiler matches each MODEL node against one fact;
 * it does not resolve "latest" or fetch trust roots. */
typedef struct ef_pipeline_model_fact {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_PIPELINE_MODEL_FACT_VERSION */
    char model_id[EF_MODEL_ID_MAX + 1];
    int64_t model_version;
    char variant[EF_MODEL_VARIANT_MAX + 1];
    char manifest_digest[EF_MODEL_DIGEST_HEX + 1];
    char runtime_id[EF_RUNTIME_ID_MAX + 1];
    char runtime_version[EF_RUNTIME_VERSION_MAX + 1];
    char runtime_build_id[EF_RUNTIME_BUILD_MAX + 1];
    char capability_snapshot_key[EF_MODEL_DIGEST_HEX + 1];
    uint32_t trusted; /* must be 1 (M2 trust verdict for exact digest) */
    uint32_t compatible; /* must be 1 (M3 resolver verdict compatible) */
    uint32_t stale; /* must be 0 */
    uint32_t flags; /* must be 0 */
} ef_pipeline_model_fact_t;

typedef struct ef_pipeline_compile_inputs {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_PIPELINE_COMPILE_INPUTS_VERSION */
    const ef_runtime_capabilities_t* capabilities; /* optional current snapshot; facts must match it */
    const ef_pipeline_model_fact_t* model_facts;
    uint32_t model_fact_count;
    uint64_t resource_limit_bytes; /* required > 0; sum of node resource estimates */
    uint32_t flags; /* must be 0 */
} ef_pipeline_compile_inputs_t;

typedef struct ef_pipeline_diagnostic {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_PIPELINE_DIAGNOSTIC_VERSION */
    ef_status_t status;
    ef_pipeline_diagnostic_code_t code;
    uint32_t node_id; /* 0 when not node-specific */
    char message[EF_PIPELINE_DETAIL_MAX];
    char cycle_witness[EF_PIPELINE_DETAIL_MAX]; /* e.g. "3->1->2->3" when cycle detected */
    uint32_t flags;
} ef_pipeline_diagnostic_t;

typedef struct ef_pipeline_input_binding {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_PIPELINE_INPUT_BINDING_VERSION */
    uint32_t node_id; /* target node whose unconnected input port is a graph input */
    char port_id[EF_PIPELINE_PORT_ID_MAX + 1];
    const ef_tensor_desc_t* input; /* borrowed at run start, copied; must match declared port */
    uint32_t flags; /* must be 0 */
} ef_pipeline_input_binding_t;

typedef struct ef_pipeline_session_binding {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_PIPELINE_SESSION_BINDING_VERSION */
    char model_id[EF_MODEL_ID_MAX + 1];
    uint64_t model_version;
    char variant[EF_MODEL_VARIANT_MAX + 1];
    char manifest_digest[EF_MODEL_DIGEST_HEX + 1];
    ef_session_t* session; /* M4 session pinned to the exact plan model identity */
    uint32_t flags; /* must be 0 */
} ef_pipeline_session_binding_t;

typedef struct ef_pipeline_run_options {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_PIPELINE_RUN_OPTIONS_VERSION */
    ef_scheduler_t* scheduler; /* required global M5 scheduler */
    const ef_pipeline_input_binding_t* inputs;
    uint32_t input_count;
    const ef_pipeline_session_binding_t* sessions;
    uint32_t session_count;
    uint64_t deadline_offset_ns; /* 0 = none; relative to run start */
    uint32_t max_inflight_nodes; /* 0 = default 4; 1..EF_PIPELINE_MAX_NODES */
    uint64_t max_live_intermediate_bytes; /* 0 = default 64 MiB */
    uint32_t max_live_values; /* 0 = default 128 */
    uint32_t flags; /* must be 0 */
} ef_pipeline_run_options_t;

typedef struct ef_pipeline_node_status {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_PIPELINE_NODE_STATUS_VERSION */
    uint32_t node_id;
    ef_pipeline_node_state_t state;
    ef_status_t result_status;
    char reason[EF_PIPELINE_DETAIL_MAX];
    uint64_t queue_wait_ns;
    uint64_t service_ns;
    uint32_t submit_order;
    uint32_t completion_order;
    uint32_t flags;
} ef_pipeline_node_status_t;

typedef struct ef_pipeline_result {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_PIPELINE_RESULT_VERSION */
    ef_pipeline_run_status_t run_status;
    ef_status_t result_status;
    char plan_digest[EF_MODEL_DIGEST_HEX + 1];
    char reason[EF_PIPELINE_DETAIL_MAX];
    ef_pipeline_node_status_t* node_statuses; /* caller-allocated array */
    uint32_t node_status_capacity;
    uint32_t node_status_count;
    ef_buf_t** output_bufs; /* caller-allocated array; outputs in descriptor order */
    uint32_t output_capacity;
    uint32_t output_count;
    uint32_t flags;
} ef_pipeline_result_t;

/* Compiles/validates a bounded typed graph into an immutable plan. No model
 * loading, session opening, memory reservation or M5 submission occurs. */
EF_API ef_status_t ef_pipeline_compile(
    const ef_pipeline_descriptor_t* descriptor,
    const ef_pipeline_compile_inputs_t* inputs,
    ef_pipeline_plan_t** out_plan,
    ef_pipeline_diagnostic_t* out_diagnostic
);

/* Writes the SHA-256 hex digest of the immutable plan identity. */
EF_API ef_status_t ef_pipeline_plan_digest(
    const ef_pipeline_plan_t* plan,
    char out_digest[EF_MODEL_DIGEST_HEX + 1]
);

/* Releases the plan token. NULL is a no-op. */
EF_API void ef_pipeline_plan_destroy(ef_pipeline_plan_t* plan);

/* Executes a compiled plan synchronously on the caller thread, submitting every
 * ready node as an M5 scheduler task (never creating graph threads). Returns
 * EF_OK for COMPLETED/PARTIAL_SUCCESS/SKIPPED, EF_RUNTIME_ERROR for FAILED,
 * EF_CANCELLED for CANCELLED and EF_TIMEOUT for DEADLINE_EXCEEDED; result
 * fields are filled for every terminal run. */
EF_API ef_status_t ef_pipeline_run(
    const ef_pipeline_plan_t* plan,
    const ef_pipeline_run_options_t* options,
    ef_pipeline_result_t* out_result
);

#ifdef __cplusplus
}
#endif

#endif
