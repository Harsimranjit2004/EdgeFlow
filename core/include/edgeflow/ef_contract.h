/* EdgeFlow M8 Contracts + Predictor — additive public C ABI (ADR-0025).
 *
 * Immutable, versioned, bounded typed contracts for model/operation
 * boundaries; four-layer validation (structure -> static types/shapes/layouts
 * -> runtime capability compatibility -> instance values/outputs); allowlisted
 * conversion/operation registry with declared copies/resources; named
 * predictor registry with exact dependency resolution and M0 predictor factory
 * hand-off. No runtime-specific types cross this header: M3/M4/M5 own
 * execution, capability snapshots and sessions.
 */
#ifndef EDGEFLOW_EF_CONTRACT_H
#define EDGEFLOW_EF_CONTRACT_H

#include "edgeflow/ef_model.h"
#include "edgeflow/ef_runtime.h"
#include "edgeflow/ef_status.h"
#include "edgeflow/ef_trust.h"
#include "edgeflow/ef_types.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EF_CONTRACT_SCHEMA_VERSION 1u
#define EF_CONTRACT_VERSION 1u
#define EF_CONTRACT_TENSOR_VERSION 1u
#define EF_CONTRACT_BOUND_VALUE_VERSION 1u
#define EF_CONTRACT_ERROR_VERSION 1u
#define EF_OPERATION_INFO_VERSION 1u
#define EF_OPERATION_DESC_VERSION 1u
#define EF_OPERATION_OUTPUT_VERSION 1u
#define EF_INPUT_PROVIDER_INFO_VERSION 1u
#define EF_PREDICTOR_SPEC_VERSION 1u
#define EF_PREDICTOR_INFO_VERSION 1u
#define EF_PREDICTOR_RESOLUTION_VERSION 1u

#define EF_CONTRACT_MAX_PORTS 4u
#define EF_CONTRACT_MAX_METADATA_BYTES 128u
#define EF_CONTRACT_ID_MAX 64u
#define EF_CONTRACT_PORT_NAME_MAX 32u
#define EF_CONTRACT_NAMESPACE_MAX 32u
#define EF_CONTRACT_OP_ID_MAX 64u
#define EF_CONTRACT_ERROR_MESSAGE_MAX 160u
#define EF_CONTRACT_ERROR_FIELD_MAX 48u
#define EF_CONTRACT_DIGEST_HEX 64u
#define EF_PREDICTOR_MAX_OPS 4u
#define EF_CONTRACT_MAX_DIMENSION (1u << 30)
#define EF_CONTRACT_MAX_TEXT_BYTES 32768u
#define EF_OPERATION_MAX_RESOURCE_BYTES (1ull << 32)
#define EF_CONTRACT_MAX_BOUND_RANK EF_MAX_TENSOR_RANK

typedef enum ef_contract_layout {
    EF_CONTRACT_LAYOUT_UNSPECIFIED = 0,
    EF_CONTRACT_LAYOUT_NCHW = 1,
    EF_CONTRACT_LAYOUT_NHWC = 2,
    EF_CONTRACT_LAYOUT_FLAT = 3
} ef_contract_layout_t;

typedef enum ef_contract_normalization {
    EF_CONTRACT_NORMALIZATION_UNSPECIFIED = 0,
    EF_CONTRACT_NORMALIZATION_NONE = 1,
    EF_CONTRACT_NORMALIZATION_UNIT_RANGE_0_1 = 2,
    EF_CONTRACT_NORMALIZATION_UNIT_RANGE_MINUS1_1 = 3,
    EF_CONTRACT_NORMALIZATION_AFFINE_DECLARED = 4
} ef_contract_normalization_t;

typedef enum ef_contract_semantic {
    EF_CONTRACT_SEMANTIC_UNSPECIFIED = 0,
    EF_CONTRACT_SEMANTIC_GENERIC = 1,
    EF_CONTRACT_SEMANTIC_IMAGE_RGB = 2,
    EF_CONTRACT_SEMANTIC_IMAGE_GRAYSCALE = 3,
    EF_CONTRACT_SEMANTIC_EMBEDDING = 4,
    EF_CONTRACT_SEMANTIC_LOGITS = 5,
    EF_CONTRACT_SEMANTIC_COORDINATES = 6,
    EF_CONTRACT_SEMANTIC_BOOLEAN_METADATA = 7,
    EF_CONTRACT_SEMANTIC_STATISTICS = 8
} ef_contract_semantic_t;

typedef enum ef_contract_optionality {
    EF_CONTRACT_OPTIONALITY_UNSPECIFIED = 0,
    EF_CONTRACT_OPTIONALITY_REQUIRED = 1,
    EF_CONTRACT_OPTIONALITY_OPTIONAL = 2
} ef_contract_optionality_t;

#define EF_CONTRACT_TENSOR_FLAG_REQUIRE_FINITE 1u
#define EF_CONTRACT_TENSOR_FLAG_ALLOW_MASK 1u

typedef enum ef_contract_layer {
    EF_CONTRACT_LAYER_NONE = 0,
    EF_CONTRACT_LAYER_STRUCTURE = 1,
    EF_CONTRACT_LAYER_STATIC_TYPES = 2,
    EF_CONTRACT_LAYER_RUNTIME_COMPAT = 3,
    EF_CONTRACT_LAYER_INSTANCE_VALUES = 4,
    EF_CONTRACT_LAYER_OPERATION = 5,
    EF_CONTRACT_LAYER_PREDICTOR = 6
} ef_contract_layer_t;

typedef enum ef_contract_error_code {
    EF_CONTRACT_ERROR_NONE = 0,
    /* Layer 1: structure/schema */
    EF_CONTRACT_ERR_INVALID_STRUCT = 1,
    EF_CONTRACT_ERR_INVALID_SCHEMA_VERSION,
    EF_CONTRACT_ERR_UNKNOWN_CRITICAL_FIELD,
    EF_CONTRACT_ERR_INVALID_CONTRACT_ID,
    EF_CONTRACT_ERR_INVALID_VERSION,
    EF_CONTRACT_ERR_PORT_COUNT,
    EF_CONTRACT_ERR_DUPLICATE_PORT,
    EF_CONTRACT_ERR_INVALID_PORT_NAME,
    EF_CONTRACT_ERR_INVALID_METADATA,
    EF_CONTRACT_ERR_INVALID_ENUM,
    EF_CONTRACT_ERR_INVALID_FLAGS,
    /* Layer 2: static types/shapes/layouts/constraints */
    EF_CONTRACT_ERR_INVALID_DTYPE,
    EF_CONTRACT_ERR_INVALID_RANK,
    EF_CONTRACT_ERR_INVALID_SHAPE_BOUNDS,
    EF_CONTRACT_ERR_UNSUPPORTED_DYNAMIC_SHAPE,
    EF_CONTRACT_ERR_INVALID_LAYOUT,
    EF_CONTRACT_ERR_INVALID_NORMALIZATION,
    EF_CONTRACT_ERR_INVALID_SEMANTIC,
    EF_CONTRACT_ERR_INVALID_OPTIONALITY,
    EF_CONTRACT_ERR_INVALID_PRECISION,
    EF_CONTRACT_ERR_INVALID_BOUNDS,
    EF_CONTRACT_ERR_BOUNDS_OVERFLOW,
    /* Layer 3: runtime capability compatibility */
    EF_CONTRACT_ERR_RUNTIME_SNAPSHOT_INVALID,
    EF_CONTRACT_ERR_RUNTIME_UNKNOWN_CAPABILITY,
    EF_CONTRACT_ERR_RUNTIME_UNSUPPORTED_DTYPE,
    EF_CONTRACT_ERR_RUNTIME_UNSUPPORTED_PRECISION,
    /* Layer 4: instance values/outputs */
    EF_CONTRACT_ERR_VALUE_STRUCT,
    EF_CONTRACT_ERR_VALUE_UNKNOWN_PORT,
    EF_CONTRACT_ERR_VALUE_DUPLICATE_PORT,
    EF_CONTRACT_ERR_VALUE_MISSING,
    EF_CONTRACT_ERR_VALUE_TENSOR_INVALID,
    EF_CONTRACT_ERR_VALUE_DTYPE_MISMATCH,
    EF_CONTRACT_ERR_VALUE_RANK_MISMATCH,
    EF_CONTRACT_ERR_VALUE_SHAPE_MISMATCH,
    EF_CONTRACT_ERR_VALUE_DYNAMIC_OUT_OF_BOUNDS,
    EF_CONTRACT_ERR_VALUE_LAYOUT_MISMATCH,
    EF_CONTRACT_ERR_VALUE_BYTE_LENGTH,
    EF_CONTRACT_ERR_VALUE_NON_FINITE,
    EF_CONTRACT_ERR_VALUE_OUT_OF_BOUNDS,
    EF_CONTRACT_ERR_OUTPUT_MISSING,
    EF_CONTRACT_ERR_OUTPUT_MISMATCH,
    /* Operations */
    EF_CONTRACT_ERR_CONVERSION_UNDECLARED,
    EF_CONTRACT_ERR_OPERATION_UNKNOWN,
    EF_CONTRACT_ERR_OPERATION_VERSION,
    EF_CONTRACT_ERR_OPERATION_UNAVAILABLE,
    EF_CONTRACT_ERR_OPERATION_SIGNATURE,
    EF_CONTRACT_ERR_OPERATION_INPUT,
    EF_CONTRACT_ERR_OPERATION_FAILED,
    EF_CONTRACT_ERR_OPERATION_OUTPUT_MISMATCH,
    EF_CONTRACT_ERR_OPERATION_RESOURCE,
    /* Predictor registry/resolution */
    EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID,
    EF_CONTRACT_ERR_PREDICTOR_DUPLICATE,
    EF_CONTRACT_ERR_PREDICTOR_MISSING,
    EF_CONTRACT_ERR_PREDICTOR_PROVIDER_MISSING,
    EF_CONTRACT_ERR_PREDICTOR_PROVIDER_CONTRACT,
    EF_CONTRACT_ERR_PREDICTOR_PROVIDER_DUPLICATE,
    EF_CONTRACT_ERR_PREDICTOR_MODEL_MISSING,
    EF_CONTRACT_ERR_PREDICTOR_MODEL_DIGEST,
    EF_CONTRACT_ERR_PREDICTOR_MODEL_STATE,
    EF_CONTRACT_ERR_PREDICTOR_MODEL_CONTRACT,
    EF_CONTRACT_ERR_PREDICTOR_TRUST_UNVERIFIED,
    EF_CONTRACT_ERR_PREDICTOR_TRUST_MISMATCH,
    EF_CONTRACT_ERR_PREDICTOR_RUNTIME_INCOMPATIBLE,
    EF_CONTRACT_ERR_PREDICTOR_RUNTIME_UNKNOWN,
    EF_CONTRACT_ERR_PREDICTOR_RUNTIME_CONSTRAINT,
    EF_CONTRACT_ERR_PREDICTOR_OPERATION_CHAIN,
    EF_CONTRACT_ERR_PREDICTOR_RESOLUTION_INVALID,
    EF_CONTRACT_ERR_PREDICTOR_FACTORY_FAILED
} ef_contract_error_code_t;

typedef struct ef_contract_tensor {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_CONTRACT_TENSOR_VERSION */
    char port_name[EF_CONTRACT_PORT_NAME_MAX + 1];
    ef_dtype_t dtype;
    uint32_t layout;       /* ef_contract_layout_t; UNSPECIFIED rejected */
    uint32_t optionality;  /* ef_contract_optionality_t; UNSPECIFIED rejected */
    uint32_t normalization;/* ef_contract_normalization_t; UNSPECIFIED rejected */
    uint32_t semantic;     /* ef_contract_semantic_t; UNSPECIFIED rejected */
    uint32_t quantization_bits; /* 0 or dtype-consistent bits (8/16/32/64) */
    uint32_t flags;        /* EF_CONTRACT_TENSOR_FLAG_* */
    uint32_t rank;         /* 1..EF_MAX_TENSOR_RANK */
    int64_t shape_min[EF_MAX_TENSOR_RANK];
    int64_t shape_max[EF_MAX_TENSOR_RANK]; /* min==max static; min<max bounded dynamic */
    uint32_t has_bounds;   /* 0 or 1; supported for FLOAT32/INT32/UINT8 */
    uint32_t reserved0;    /* must be 0 */
    double value_min;
    double value_max;
} ef_contract_tensor_t;

typedef struct ef_contract {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_CONTRACT_VERSION */
    char contract_id[EF_CONTRACT_ID_MAX + 1];
    uint64_t contract_version; /* >= 1; separate from model/predictor versions */
    uint32_t schema_version;   /* EF_CONTRACT_SCHEMA_VERSION */
    uint32_t flags;            /* must be 0 */
    char metadata_namespace[EF_CONTRACT_NAMESPACE_MAX + 1]; /* token if metadata nonempty */
    uint32_t app_metadata_size;
    unsigned char app_metadata[EF_CONTRACT_MAX_METADATA_BYTES];
    uint32_t input_count;      /* 0..EF_CONTRACT_MAX_PORTS */
    uint32_t output_count;     /* 0..EF_CONTRACT_MAX_PORTS; input+output >= 1 */
    ef_contract_tensor_t inputs[EF_CONTRACT_MAX_PORTS];
    ef_contract_tensor_t outputs[EF_CONTRACT_MAX_PORTS];
} ef_contract_t;

typedef struct ef_contract_error {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_CONTRACT_ERROR_VERSION */
    ef_status_t status;
    uint32_t layer; /* ef_contract_layer_t */
    uint32_t code;  /* ef_contract_error_code_t */
    int32_t port_index; /* -1 if not port-specific */
    char port_name[EF_CONTRACT_PORT_NAME_MAX + 1];
    char field[EF_CONTRACT_ERROR_FIELD_MAX + 1];
    char message[EF_CONTRACT_ERROR_MESSAGE_MAX]; /* safe generated text; no raw values */
    uint32_t flags;
} ef_contract_error_t;

typedef struct ef_contract_bound_value {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_CONTRACT_BOUND_VALUE_VERSION */
    char port_name[EF_CONTRACT_PORT_NAME_MAX + 1];
    uint32_t present; /* 0 = absent, 1 = present */
    uint32_t layout;  /* required when present; matched exactly (no implicit conversion) */
    const ef_tensor_desc_t* tensor; /* borrowed; descriptor + data for instance checks */
    uint32_t flags; /* must be 0 */
} ef_contract_bound_value_t;

typedef struct ef_operation_info {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_OPERATION_INFO_VERSION */
    char operation_id[EF_CONTRACT_OP_ID_MAX + 1];
    uint64_t operation_version;
    uint32_t declared_copies;
    uint32_t declared_allocations;
    uint32_t flags; /* bit0 = allowlisted/builtin */
} ef_operation_info_t;

typedef struct ef_operation_desc {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_OPERATION_DESC_VERSION */
    char operation_id[EF_CONTRACT_OP_ID_MAX + 1];
    uint64_t operation_version;
    ef_contract_t input_contract;  /* inputs side populated (output_count 0) */
    ef_contract_t output_contract; /* outputs side populated (input_count 0) */
    uint32_t declared_copies;
    uint32_t declared_allocations;
    uint64_t max_resource_estimate_bytes;
    uint32_t flags; /* bit0 = allowlisted */
} ef_operation_desc_t;

typedef struct ef_operation_output {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_OPERATION_OUTPUT_VERSION */
    ef_buf_t* buffer; /* owned by caller; release with ef_buf_release */
    ef_dtype_t dtype;
    uint32_t rank;
    int64_t dims[EF_MAX_TENSOR_RANK];
    uint32_t layout;
    uint64_t byte_length;
    uint32_t copies;
    uint64_t bytes_allocated;
    uint64_t estimated_bytes;
    uint32_t flags;
} ef_operation_output_t;

typedef struct ef_input_provider_info {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_INPUT_PROVIDER_INFO_VERSION */
    char provider_id[EF_CONTRACT_ID_MAX + 1];
    uint64_t provider_version;
    ef_contract_t output_contract; /* outputs side populated */
    uint32_t flags; /* must be 0 */
} ef_input_provider_info_t;

typedef struct ef_predictor_op_ref {
    char operation_id[EF_CONTRACT_OP_ID_MAX + 1];
    uint64_t operation_version;
} ef_predictor_op_ref_t;

typedef struct ef_predictor_spec {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_PREDICTOR_SPEC_VERSION */
    char predictor_id[EF_CONTRACT_ID_MAX + 1];
    uint64_t predictor_version;
    char model_id[EF_MODEL_ID_MAX + 1];
    int64_t model_version;
    char variant[EF_MODEL_VARIANT_MAX + 1];
    char manifest_digest[EF_MODEL_DIGEST_HEX + 1];
    ef_contract_t input_contract;        /* caller/provider-facing input side (inputs populated) */
    ef_contract_t output_contract;       /* caller-facing output side (outputs populated) */
    ef_contract_t model_input_contract;  /* exact model input side (inputs populated) */
    ef_contract_t model_output_contract; /* exact model output side (outputs populated) */
    char provider_id[EF_CONTRACT_ID_MAX + 1];
    uint64_t provider_version;
    uint32_t preprocess_count;
    ef_predictor_op_ref_t preprocess_ops[EF_PREDICTOR_MAX_OPS];
    uint32_t postprocess_count;
    ef_predictor_op_ref_t postprocess_ops[EF_PREDICTOR_MAX_OPS];
    char required_runtime_id[EF_RUNTIME_ID_MAX + 1]; /* empty = any compatible runtime */
    char required_capability_snapshot_key[EF_MODEL_DIGEST_HEX + 1]; /* empty = any compatible snapshot */
    uint32_t flags; /* must be 0 */
} ef_predictor_spec_t;

typedef struct ef_predictor_info {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_PREDICTOR_INFO_VERSION */
    char predictor_id[EF_CONTRACT_ID_MAX + 1];
    uint64_t predictor_version;
    uint32_t flags;
} ef_predictor_info_t;

typedef struct ef_predictor_resolution {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_PREDICTOR_RESOLUTION_VERSION */
    char predictor_id[EF_CONTRACT_ID_MAX + 1];
    uint64_t predictor_version;
    char model_id[EF_MODEL_ID_MAX + 1];
    int64_t model_version;
    char variant[EF_MODEL_VARIANT_MAX + 1];
    char manifest_digest[EF_MODEL_DIGEST_HEX + 1];
    char artifact_sha256[EF_MODEL_DIGEST_HEX + 1];
    uint64_t artifact_bytes;
    ef_model_state_t model_state;
    ef_model_verdict_t model_verdict;
    ef_runtime_resolution_t runtime_resolution;
    uint32_t trusted; /* 1 only when M2 trust verdict was trusted for exact digest */
    char trust_metadata_digest[EF_MODEL_DIGEST_HEX + 1];
    char trust_key_id[EF_TRUST_KEY_ID_MAX + 1];
    char provider_id[EF_CONTRACT_ID_MAX + 1];
    uint64_t provider_version;
    char input_contract_digest[EF_CONTRACT_DIGEST_HEX + 1];
    char output_contract_digest[EF_CONTRACT_DIGEST_HEX + 1];
    char model_input_contract_digest[EF_CONTRACT_DIGEST_HEX + 1];
    char model_output_contract_digest[EF_CONTRACT_DIGEST_HEX + 1];
    uint32_t preprocess_count;
    ef_predictor_op_ref_t preprocess_ops[EF_PREDICTOR_MAX_OPS];
    uint32_t postprocess_count;
    ef_predictor_op_ref_t postprocess_ops[EF_PREDICTOR_MAX_OPS];
    char resolution_digest[EF_CONTRACT_DIGEST_HEX + 1]; /* canonical exact pins hash */
    uint32_t flags;
} ef_predictor_resolution_t;

typedef struct ef_predictor_registry ef_predictor_registry_t;

/* Contract validation/serialization (pure, immutable, no runtime handles). */
EF_API ef_status_t ef_contract_validate(const ef_contract_t* contract,
                                        ef_contract_error_t* out_error);
EF_API ef_status_t ef_contract_digest(const ef_contract_t* contract,
                                      char out_digest[EF_CONTRACT_DIGEST_HEX + 1],
                                      ef_contract_error_t* out_error);
EF_API ef_status_t ef_contract_serialize(const ef_contract_t* contract,
                                         char* out_text, size_t capacity,
                                         size_t* out_length,
                                         ef_contract_error_t* out_error);
EF_API ef_status_t ef_contract_deserialize(const char* text, size_t length,
                                           ef_contract_t* out_contract,
                                           ef_contract_error_t* out_error);
EF_API ef_status_t ef_contract_validate_runtime(const ef_contract_t* contract,
                                                const ef_runtime_capabilities_t* capabilities,
                                                ef_contract_error_t* out_error);
EF_API ef_status_t ef_contract_validate_values(const ef_contract_t* contract,
                                               const ef_contract_bound_value_t* values,
                                               uint32_t value_count,
                                               ef_contract_error_t* out_error);
EF_API ef_status_t ef_contract_validate_outputs(const ef_contract_t* contract,
                                                const ef_contract_bound_value_t* outputs,
                                                uint32_t output_count,
                                                ef_contract_error_t* out_error);

/* Allowlisted operation registry (built-ins only through the public ABI;
 * unapproved custom executable code is never selectable by remote metadata). */
EF_API ef_status_t ef_operation_list(ef_operation_info_t* out_infos,
                                     uint32_t capacity, uint32_t* out_count);
EF_API ef_status_t ef_operation_describe(const char* operation_id,
                                         uint64_t operation_version,
                                         ef_operation_desc_t* out_desc,
                                         ef_contract_error_t* out_error);
EF_API ef_status_t ef_operation_execute(const char* operation_id,
                                        uint64_t operation_version,
                                        const ef_contract_bound_value_t* inputs,
                                        uint32_t input_count,
                                        const ef_contract_t* required_output_contract,
                                        ef_operation_output_t* out_output,
                                        ef_contract_error_t* out_error);

/* Named predictor registry + exact dependency resolution + M0 factory handoff. */
EF_API ef_status_t ef_predictor_registry_create(ef_predictor_registry_t** out_registry,
                                                ef_contract_error_t* out_error);
EF_API void ef_predictor_registry_destroy(ef_predictor_registry_t* registry);
EF_API ef_status_t ef_predictor_registry_register_provider(
    ef_predictor_registry_t* registry, const ef_input_provider_info_t* provider,
    ef_contract_error_t* out_error);
EF_API ef_status_t ef_predictor_registry_register_spec(
    ef_predictor_registry_t* registry, const ef_predictor_spec_t* spec,
    ef_contract_error_t* out_error);
EF_API ef_status_t ef_predictor_registry_lookup(ef_predictor_registry_t* registry,
                                                const char* predictor_id,
                                                uint64_t predictor_version,
                                                ef_predictor_spec_t* out_spec,
                                                ef_contract_error_t* out_error);
EF_API ef_status_t ef_predictor_registry_list(ef_predictor_registry_t* registry,
                                              ef_predictor_info_t* out_infos,
                                              uint32_t capacity, uint32_t* out_count);
EF_API ef_status_t ef_predictor_resolve(ef_predictor_registry_t* registry,
                                        const char* predictor_id,
                                        uint64_t predictor_version,
                                        ef_model_registry_t* model_registry,
                                        const ef_runtime_capabilities_t* capabilities,
                                        const ef_trust_verdict_report_t* trust_verdict,
                                        ef_predictor_resolution_t* out_resolution,
                                        ef_contract_error_t* out_error);
EF_API ef_status_t ef_predictor_create_from_resolution(ef_engine_t* engine,
                                                       ef_model_registry_t* model_registry,
                                                       const ef_predictor_resolution_t* resolution,
                                                       ef_predictor_t** out_predictor,
                                                       ef_contract_error_t* out_error);
EF_API ef_status_t ef_predictor_spec_serialize(const ef_predictor_spec_t* spec,
                                               char* out_text, size_t capacity,
                                               size_t* out_length,
                                               ef_contract_error_t* out_error);
EF_API ef_status_t ef_predictor_spec_deserialize(const char* text, size_t length,
                                                 ef_predictor_spec_t* out_spec,
                                                 ef_contract_error_t* out_error);

#ifdef __cplusplus
}
#endif

#endif /* EDGEFLOW_EF_CONTRACT_H */
