#ifndef EDGEFLOW_PREDICTOR_H
#define EDGEFLOW_PREDICTOR_H

#include "ef_types.h"
#include "ef_export.h"
#include "ef_status.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Creates a predictor bound to `engine` and to the executor registered under
 * `model_name`, and registers it as an opaque handle.
 *
 * `*out_predictor` is set to NULL before validation, so a failed call never
 * publishes a handle. On EF_OK the caller owns exactly one reference and must
 * call ef_predictor_destroy exactly once.
 *
 * The predictor retains a shared reference to the engine, so it stays usable
 * after the caller releases its own ef_engine_t handle. Releasing the engine
 * handle does prevent new predictors from being created on it.
 *
 * Errors: EF_INVALID_ARGUMENT for a null `out_predictor`, a null `model_name`
 * or an empty name; EF_INVALID_HANDLE for a null, stale or foreign engine
 * handle; EF_NOT_FOUND when no executor is registered under that name;
 * EF_INTERNAL_ERROR if the handle cannot be registered. */
EF_API ef_status_t ef_predictor_create(
    ef_engine_t* engine,
    const char* model_name,
    ef_predictor_t** out_predictor
);

/* Prepares the predictor for execution. Synchronous and idempotent: repeated
 * calls warm one instance and later calls are cheap. Never runs a prediction.
 * Not required before ef_predictor_predict. */
EF_API ef_status_t ef_predictor_warm(
    ef_predictor_t* predictor
);

/* Writes the predictor's expected input contract into `out_desc`.
 *
 * The caller sets `struct_size = sizeof(ef_tensor_desc_t)` and
 * `struct_version = EF_TENSOR_DESC_VERSION` before the call. On success the
 * function fills dtype, rank and shape[0..rank); `data` is set to NULL and
 * `data_size` to the required byte count. Shape entries beyond `rank` are zero.
 *
 * Errors: EF_INVALID_ARGUMENT for a null pointer or an undersized struct;
 * EF_NOT_SUPPORTED for an unknown descriptor version; EF_INVALID_HANDLE for a
 * null, stale or foreign predictor handle. */
EF_API ef_status_t ef_predictor_input_spec(
    const ef_predictor_t* predictor,
    ef_tensor_desc_t* out_desc
);

/* Writes the predictor's expected output contract. Same rules as
 * ef_predictor_input_spec: the buffer returned by ef_predictor_predict holds
 * exactly `data_size` bytes of `dtype` laid out as `shape`. */
EF_API ef_status_t ef_predictor_output_spec(
    const ef_predictor_t* predictor,
    ef_tensor_desc_t* out_desc
);

/* Runs one prediction synchronously on the calling thread.
 *
 * `input` is borrowed for the duration of the call: its bytes are copied into
 * EdgeFlow-owned storage before execution, the caller keeps ownership of
 * `data`, and the pointer is never stored past the call. Its metadata must
 * match the predictor's input contract exactly (dtype, rank, dimensions,
 * byte count).
 *
 * On EF_OK `*out_buf` is a new ef_buf_t owned by the caller and valid until
 * ef_buf_release (see ADR-0001). Nothing is published on failure, and no
 * background work is left running.
 *
 * Errors: EF_INVALID_ARGUMENT for a null or incompatible input;
 * EF_INVALID_HANDLE for a bad predictor handle; EF_OUT_OF_MEMORY for the input
 * copy; EF_RUNTIME_ERROR when the executor returns no output or the wrong
 * output size. */
EF_API ef_status_t ef_predictor_predict(
    ef_predictor_t* predictor,
    const ef_tensor_desc_t* input,
    ef_buf_t** out_buf
);

/* Releases the caller's predictor reference.
 *
 * NULL is a no-op that clears the last error. A stale or foreign handle reports
 * EF_INVALID_HANDLE and is never dereferenced. Releasing a predictor while a
 * synchronous call is in flight on another thread is safe: the in-flight call
 * keeps the object alive, and it is destroyed when the last reference drops. */
EF_API void ef_predictor_destroy(
    ef_predictor_t* predictor
);

#ifdef __cplusplus
}
#endif

#endif
