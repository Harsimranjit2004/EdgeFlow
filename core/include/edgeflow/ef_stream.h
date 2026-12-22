/* EdgeFlow M10 Streaming — additive public C ABI (ADR-0027).
 *
 * Modality-neutral stream packets/sources/clocks, bounded per-edge rings with
 * explicit overflow/backpressure and exact drop accounting, timestamp mapping
 * provenance/GAP/EOS, source lifecycle/generation with EdgeFlow-owned payload
 * tokens (never untracked raw pointers), and a bounded continuous processor
 * driving M6 pipelines through M5 scheduling (no per-stream worker pools).
 * Host slice only; platform camera/native buffer providers remain behind
 * future M14 adapters and are Unverified until physical device tests.
 */
#ifndef EDGEFLOW_EF_STREAM_H
#define EDGEFLOW_EF_STREAM_H

#include "edgeflow/ef_buf.h"
#include "edgeflow/ef_contract.h"
#include "edgeflow/ef_model.h"
#include "edgeflow/ef_pipeline.h"
#include "edgeflow/ef_scheduler.h"
#include "edgeflow/ef_status.h"
#include "edgeflow/ef_types.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EF_STREAM_CONFIG_VERSION 1u
#define EF_STREAM_EDGE_CONFIG_VERSION 1u
#define EF_STREAM_PACKET_VERSION 1u
#define EF_STREAM_PUSH_VERSION 1u
#define EF_STREAM_STATS_VERSION 1u
#define EF_STREAM_SOURCE_STATE_VERSION 1u
#define EF_STREAM_SOURCE_RESULT_VERSION 1u
#define EF_STREAM_PROCESSOR_CONFIG_VERSION 1u
#define EF_STREAM_PROCESS_OUTCOME_VERSION 1u
#define EF_STREAM_RESULT_VERSION 1u
#define EF_STREAM_PROCESSOR_STATS_VERSION 1u
#define EF_STREAM_ERROR_VERSION 1u

#define EF_STREAM_MAX_EDGES 4u
#define EF_STREAM_MAX_PACKET_BYTES (16ull * 1024ull * 1024ull)
#define EF_STREAM_SLOT_OVERHEAD_BYTES 128ull
#define EF_STREAM_ID_MAX 32u
#define EF_STREAM_EDGE_ID_MAX 32u
#define EF_STREAM_CAPACITY_ITEMS_MAX 64u
#define EF_STREAM_MAX_OUTPUTS 4u
#define EF_STREAM_MAX_DIMENSIONS 8u
#define EF_STREAM_GAP_COUNT_MAX 0xFFFFFFFFull

typedef struct ef_stream ef_stream_t;
typedef struct ef_stream_processor ef_stream_processor_t;

typedef enum ef_stream_policy {
    EF_STREAM_POLICY_LATEST_ONLY = 1,
    EF_STREAM_POLICY_PRESERVE_ALL_REJECT_NEW = 2,
    EF_STREAM_POLICY_BLOCK_IF_ALLOWED = 3
} ef_stream_policy_t;

typedef enum ef_stream_topology {
    EF_STREAM_TOPOLOGY_SPSC = 1,
    EF_STREAM_TOPOLOGY_MPSC = 2
} ef_stream_topology_t;

typedef enum ef_stream_source_state_value {
    EF_STREAM_STATE_CONFIGURED = 1,
    EF_STREAM_STATE_RUNNING = 2,
    EF_STREAM_STATE_PAUSED = 3,
    EF_STREAM_STATE_STOPPED = 4,
    EF_STREAM_STATE_UNAVAILABLE = 5,
    EF_STREAM_STATE_PERMISSION_DENIED = 6,
    EF_STREAM_STATE_EOS = 7,
    EF_STREAM_STATE_FAILED = 8
} ef_stream_source_state_value_t;

typedef enum ef_stream_source_command_value {
    EF_STREAM_CMD_CONFIGURE = 1,
    EF_STREAM_CMD_START = 2,
    EF_STREAM_CMD_PAUSE = 3,
    EF_STREAM_CMD_RESUME = 4,
    EF_STREAM_CMD_STOP = 5,
    EF_STREAM_CMD_RESTART = 6
} ef_stream_source_command_value_t;

typedef enum ef_stream_source_event {
    EF_STREAM_EVENT_NONE = 0,
    EF_STREAM_EVENT_STARTED = 1,
    EF_STREAM_EVENT_PAUSED = 2,
    EF_STREAM_EVENT_RESUMED = 3,
    EF_STREAM_EVENT_STOPPED = 4,
    EF_STREAM_EVENT_RESTARTED = 5,
    EF_STREAM_EVENT_UNAVAILABLE = 6,
    EF_STREAM_EVENT_PERMISSION_DENIED = 7,
    EF_STREAM_EVENT_EOS = 8,
    EF_STREAM_EVENT_FAILED = 9,
    EF_STREAM_EVENT_DUPLICATE_COMMAND = 10,
    EF_STREAM_EVENT_GENERATION_OVERFLOW = 11
} ef_stream_source_event_t;

typedef enum ef_stream_clock_mapping_method {
    EF_STREAM_CLOCK_MAPPING_NONE = 0,
    EF_STREAM_CLOCK_MAPPING_OFFSET = 1,
    EF_STREAM_CLOCK_MAPPING_PLATFORM_SYNC = 2
} ef_stream_clock_mapping_method_t;

#define EF_STREAM_PACKET_FLAG_GAP 1u
#define EF_STREAM_PACKET_FLAG_EOS 2u
#define EF_STREAM_PACKET_FLAG_DISCONTINUITY 4u
#define EF_STREAM_PACKET_FLAG_TIMESTAMP_UNAVAILABLE 8u
#define EF_STREAM_PACKET_FLAG_DEADLINE_EXPIRED 16u
#define EF_STREAM_PACKET_FLAG_ALLOW_MASK 31u

typedef enum ef_stream_error_code {
    EF_STREAM_ERR_NONE = 0,
    EF_STREAM_ERR_INVALID_STRUCT = 1,
    EF_STREAM_ERR_INVALID_FIELD = 2,
    EF_STREAM_ERR_INVALID_ENUM = 3,
    EF_STREAM_ERR_UNKNOWN_EDGE = 4,
    EF_STREAM_ERR_INVALID_STATE = 5,
    EF_STREAM_ERR_STALE_GENERATION = 6,
    EF_STREAM_ERR_SEQUENCE_ORDER = 7,
    EF_STREAM_ERR_UNKNOWN_CLOCK = 8,
    EF_STREAM_ERR_INVALID_CLOCK_MAPPING = 9,
    EF_STREAM_ERR_MALFORMED_PACKET = 10,
    EF_STREAM_ERR_UNKNOWN_PAYLOAD_TYPE = 11,
    EF_STREAM_ERR_DEADLINE_EXPIRED = 12,
    EF_STREAM_ERR_QUEUE_FULL = 13,
    EF_STREAM_ERR_PACKET_OVERSIZE = 14,
    EF_STREAM_ERR_BLOCK_FORBIDDEN = 15,
    EF_STREAM_ERR_GENERATION_OVERFLOW = 16,
    EF_STREAM_ERR_STALE_RESULT = 17,
    EF_STREAM_ERR_OUTPUT_FULL = 18,
    EF_STREAM_ERR_UNKNOWN_TOKEN = 19,
    EF_STREAM_ERR_DOUBLE_RELEASE = 20,
    EF_STREAM_ERR_PROCESSOR_FAILED = 21
} ef_stream_error_code_t;

typedef struct ef_stream_error {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_STREAM_ERROR_VERSION */
    ef_status_t status;
    uint32_t code;
    char field[48];
    char message[160];
    uint32_t flags;
} ef_stream_error_t;

typedef struct ef_stream_edge_config {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_STREAM_EDGE_CONFIG_VERSION */
    char edge_id[EF_STREAM_EDGE_ID_MAX + 1];
    uint32_t capacity_items; /* 1..EF_STREAM_CAPACITY_ITEMS_MAX */
    uint64_t capacity_bytes; /* includes EF_STREAM_SLOT_OVERHEAD_BYTES per item */
    uint32_t policy;         /* ef_stream_policy_t */
    uint32_t topology;       /* ef_stream_topology_t */
    uint32_t producer_may_block; /* 0/1; required for BLOCK_IF_ALLOWED */
    uint32_t max_packet_bytes;   /* <= EF_STREAM_MAX_PACKET_BYTES; 0 => global max */
    uint32_t flags; /* must be 0 */
} ef_stream_edge_config_t;

typedef struct ef_stream_config {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_STREAM_CONFIG_VERSION */
    char stream_id[EF_STREAM_ID_MAX + 1];
    char source_id[EF_STREAM_ID_MAX + 1];
    uint32_t edge_count; /* 1..EF_STREAM_MAX_EDGES */
    ef_stream_edge_config_t edges[EF_STREAM_MAX_EDGES];
    uint32_t flags; /* must be 0 */
} ef_stream_config_t;

typedef struct ef_stream_packet {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_STREAM_PACKET_VERSION */
    char stream_id[EF_STREAM_ID_MAX + 1];
    char source_id[EF_STREAM_ID_MAX + 1];
    char edge_id[EF_STREAM_EDGE_ID_MAX + 1];
    char clock_id[EF_STREAM_ID_MAX + 1];
    uint64_t generation;
    uint64_t sequence;
    uint64_t source_timestamp_ns;
    uint32_t timestamp_mapping_valid;
    uint32_t clock_mapping_method;
    uint64_t clock_mapping_offset_ns;
    uint64_t clock_mapping_uncertainty_ns;
    uint64_t clock_mapping_age_ns;
    uint64_t mapped_monotonic_ns;
    uint32_t payload_kind; /* 1 = EdgeFlow-owned copied bytes */
    uint32_t payload_dtype;
    uint32_t payload_rank;
    uint32_t payload_layout;
    uint64_t payload_dims[EF_STREAM_MAX_DIMENSIONS];
    uint64_t payload_bytes;
    uint64_t payload_token; /* EdgeFlow-owned token/reference; release exactly once */
    char contract_digest[EF_MODEL_DIGEST_HEX + 1]; /* empty or 64 lowercase hex (M8 metadata) */
    uint32_t flags; /* GAP/EOS/DISCONTINUITY/TIMESTAMP_UNAVAILABLE/DEADLINE_EXPIRED */
    uint64_t gap_start_sequence;
    uint32_t gap_count;
    uint32_t deadline_valid;
    uint64_t deadline_monotonic_ns;
    uint64_t enqueue_monotonic_ns;
    uint32_t reserved0;
} ef_stream_packet_t;

typedef struct ef_stream_push {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_STREAM_PUSH_VERSION */
    char stream_id[EF_STREAM_ID_MAX + 1];
    char source_id[EF_STREAM_ID_MAX + 1];
    char edge_id[EF_STREAM_EDGE_ID_MAX + 1];
    uint64_t generation;
    uint64_t sequence;
    char clock_id[EF_STREAM_ID_MAX + 1];
    uint64_t source_timestamp_ns;
    uint32_t timestamp_mapping_valid;
    uint32_t clock_mapping_method;
    uint64_t clock_mapping_offset_ns;
    uint64_t clock_mapping_uncertainty_ns;
    uint64_t clock_mapping_age_ns;
    uint64_t mapped_monotonic_ns; /* required when timestamp_mapping_valid=1 and method=PLATFORM_SYNC */
    uint32_t payload_dtype;
    uint32_t payload_rank;
    uint32_t payload_layout;
    uint64_t payload_dims[EF_STREAM_MAX_DIMENSIONS];
    const void* payload_data; /* borrowed for call duration only; copied on acceptance */
    uint64_t payload_bytes;
    char contract_digest[EF_MODEL_DIGEST_HEX + 1];
    uint32_t packet_flags; /* caller may set EOS/DISCONTINUITY only */
    uint32_t deadline_valid;
    uint64_t deadline_monotonic_ns;
    uint64_t now_monotonic_ns;
    uint32_t flags; /* must be 0 */
} ef_stream_push_t;

typedef struct ef_stream_stats {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_STREAM_STATS_VERSION */
    char edge_id[EF_STREAM_EDGE_ID_MAX + 1];
    uint32_t capacity_items;
    uint64_t capacity_bytes;
    uint32_t policy;
    uint32_t topology;
    uint32_t items;          /* current queued slots */
    uint64_t bytes;          /* current queued bytes incl slot overhead */
    uint32_t high_water_items;
    uint64_t high_water_bytes;
    uint64_t accepted_packets;
    uint64_t dropped_packets;    /* latest-only evictions + drain/restart discards */
    uint64_t dropped_bytes;
    uint64_t rejected_packets;   /* full/oversize/block-forbidden/invalid */
    uint64_t stale_generation_rejected;
    uint64_t sequence_rejected;
    uint64_t deadline_rejected;
    uint64_t gap_packets;
    uint64_t gap_sequences;
    uint64_t popped_packets;
    uint64_t active_payload_tokens;
    uint64_t released_payloads;
    uint64_t double_release_attempts;
    uint32_t eos_seen;
    uint32_t high_water_slots_valid;
    uint32_t flags;
} ef_stream_stats_t;

typedef struct ef_stream_source_state {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_STREAM_SOURCE_STATE_VERSION */
    uint32_t state;          /* ef_stream_source_state_value_t */
    uint32_t last_event;     /* ef_stream_source_event_t */
    uint64_t generation;
    uint64_t last_sequence;  /* 0 if none */
    uint32_t sequence_valid;
    uint32_t flags;
} ef_stream_source_state_t;

typedef struct ef_stream_source_result {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_STREAM_SOURCE_RESULT_VERSION */
    uint32_t state;
    uint32_t event;
    uint64_t generation;
    uint32_t dropped_packets; /* queued packets dropped by stop/restart */
    uint32_t flags;
} ef_stream_source_result_t;

typedef struct ef_stream_processor_config {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_STREAM_PROCESSOR_CONFIG_VERSION */
    ef_stream_t* stream;
    char edge_id[EF_STREAM_EDGE_ID_MAX + 1];
    ef_pipeline_plan_t* plan;     /* borrowed; must outlive processor; M6 compiled plan */
    ef_scheduler_t* scheduler;    /* borrowed; M5 global scheduler used by M6 run */
    uint32_t input_node_id;
    char input_port_id[EF_CONTRACT_PORT_NAME_MAX + 1];
    uint32_t max_inflight; /* 1..4; synchronous poll processes one at a time */
    uint32_t max_outputs;  /* 1..EF_STREAM_MAX_OUTPUTS */
    uint64_t max_output_bytes; /* 1..1<<30 */
    uint32_t output_policy; /* EF_STREAM_POLICY_PRESERVE_ALL_REJECT_NEW or LATEST_ONLY */
    uint32_t flags; /* must be 0 */
} ef_stream_processor_config_t;

typedef struct ef_stream_process_outcome {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_STREAM_PROCESS_OUTCOME_VERSION */
    uint32_t processed;      /* 1 if a packet was run; 0 if none available */
    uint64_t sequence;
    uint64_t generation;
    ef_status_t run_status;
    uint32_t outputs_queued;
    uint32_t stale_dropped;
    uint32_t flags;
} ef_stream_process_outcome_t;

typedef struct ef_stream_result {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_STREAM_RESULT_VERSION */
    uint64_t generation;
    uint64_t sequence;
    uint64_t source_timestamp_ns;
    uint32_t output_count;
    ef_buf_t* outputs[EF_STREAM_MAX_OUTPUTS]; /* caller owns; release with ef_buf_release */
    uint64_t output_bytes;
    uint32_t flags;
} ef_stream_result_t;

typedef struct ef_stream_processor_stats {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_STREAM_PROCESSOR_STATS_VERSION */
    uint32_t inflight;
    uint32_t output_items;
    uint64_t output_bytes;
    uint64_t processed_packets;
    uint64_t stale_results_dropped;
    uint64_t scheduler_rejected;
    uint64_t run_failures;
    uint64_t outputs_dropped;
    uint64_t outputs_rejected;
    uint64_t results_popped;
    uint32_t high_water_output_items;
    uint64_t high_water_output_bytes;
    uint32_t flags;
} ef_stream_processor_stats_t;

EF_API ef_status_t ef_stream_create(const ef_stream_config_t* config,
                                    ef_stream_t** out_stream, ef_stream_error_t* out_error);
EF_API void ef_stream_destroy(ef_stream_t* stream);
EF_API ef_status_t ef_stream_source_command(ef_stream_t* stream, uint32_t command,
                                            uint64_t now_monotonic_ns,
                                            ef_stream_source_result_t* out_result,
                                            ef_stream_error_t* out_error);
EF_API ef_status_t ef_stream_source_event(ef_stream_t* stream, uint32_t event,
                                          ef_stream_source_result_t* out_result,
                                          ef_stream_error_t* out_error);
EF_API ef_status_t ef_stream_source_state(ef_stream_t* stream,
                                          ef_stream_source_state_t* out_state,
                                          ef_stream_error_t* out_error);
EF_API ef_status_t ef_stream_push(ef_stream_t* stream, const ef_stream_push_t* push,
                                  ef_stream_packet_t* out_packet,
                                  ef_stream_error_t* out_error);
EF_API ef_status_t ef_stream_pop(ef_stream_t* stream, const char* edge_id, uint64_t now_ns,
                                 ef_stream_packet_t* out_packet, ef_stream_error_t* out_error);
EF_API ef_status_t ef_stream_payload_view(ef_stream_t* stream, uint64_t payload_token,
                                          const void** out_data, uint64_t* out_size,
                                          ef_stream_error_t* out_error);
EF_API ef_status_t ef_stream_packet_release(ef_stream_t* stream, uint64_t payload_token,
                                            ef_stream_error_t* out_error);
EF_API ef_status_t ef_stream_packet_serialize(const ef_stream_packet_t* packet,
                                              char* out_text, size_t capacity,
                                              size_t* out_length,
                                              ef_stream_error_t* out_error);
EF_API ef_status_t ef_stream_packet_deserialize(const char* text, size_t length,
                                                ef_stream_packet_t* out_packet,
                                                ef_stream_error_t* out_error);
EF_API ef_status_t ef_stream_edge_stats(ef_stream_t* stream, const char* edge_id,
                                        ef_stream_stats_t* out_stats,
                                        ef_stream_error_t* out_error);
EF_API ef_status_t ef_stream_edge_drain(ef_stream_t* stream, const char* edge_id,
                                        uint32_t* out_dropped, ef_stream_error_t* out_error);

EF_API ef_status_t ef_stream_processor_create(const ef_stream_processor_config_t* config,
                                              ef_stream_processor_t** out_processor,
                                              ef_stream_error_t* out_error);
EF_API void ef_stream_processor_destroy(ef_stream_processor_t* processor);
EF_API ef_status_t ef_stream_process_poll(ef_stream_processor_t* processor, uint64_t now_ns,
                                          ef_stream_process_outcome_t* out_outcome,
                                          ef_stream_error_t* out_error);
EF_API ef_status_t ef_stream_result_pop(ef_stream_processor_t* processor,
                                        ef_stream_result_t* out_result,
                                        ef_stream_error_t* out_error);
EF_API ef_status_t ef_stream_processor_stats_get(ef_stream_processor_t* processor,
                                                 ef_stream_processor_stats_t* out_stats,
                                                 ef_stream_error_t* out_error);

#ifdef __cplusplus
}
#endif

#endif /* EDGEFLOW_EF_STREAM_H */
