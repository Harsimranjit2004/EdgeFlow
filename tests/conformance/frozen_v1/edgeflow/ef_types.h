#ifndef EDGEFLOW_EF_TYPES_H
#define EDGEFLOW_EF_TYPES_H

#include <stdint.h>
#include <stddef.h>



#define EF_ENGINE_CONFIG_VERSION 1u

typedef struct ef_engine_config {
    uint32_t struct_size;
    uint32_t struct_version;
    uint32_t max_sessions;
    const char* storage_root;
    uint32_t flags;
} ef_engine_config_t;
typedef struct ef_engine ef_engine_t;
typedef struct ef_predictor ef_predictor_t;
typedef struct ef_run ef_run_t;
typedef struct ef_buf ef_buf_t;

/* M0 supports fixed-rank contiguous tensors up to rank 8. */
#define EF_MAX_TENSOR_RANK 8u
#define EF_TENSOR_DESC_VERSION 1u

typedef int32_t ef_dtype_t;

enum {
    EF_DTYPE_UNKNOWN = 0,
    EF_DTYPE_FLOAT32 = 1,
    EF_DTYPE_FLOAT16 = 2,
    EF_DTYPE_INT8    = 3,
    EF_DTYPE_UINT8   = 4,
    EF_DTYPE_INT32   = 5,
    EF_DTYPE_INT64   = 6,
    EF_DTYPE_BOOL    = 7
};


/*
 * Tensor descriptor v1. Shape dimensions are positive and row-major
 * contiguous layout is assumed. flags must be zero in M0. `data` is borrowed
 * by the caller and is never dereferenced by metadata validation; it must point
 * to at least data_size accessible bytes for any later consumer. A declared
 * data_size cannot prove that the pointed-to memory is actually accessible.
 * The descriptor and its arrays must remain valid during the validation call;
 * validated TensorSpec metadata is copied and retains no descriptor pointers.
 */
typedef struct ef_tensor_desc {
    uint32_t struct_size;
    uint32_t struct_version;
    ef_dtype_t dtype;
    uint32_t rank;
    int64_t shape[EF_MAX_TENSOR_RANK];
    uint32_t flags;
    void* data;
    size_t data_size;
} ef_tensor_desc_t;
#endif
