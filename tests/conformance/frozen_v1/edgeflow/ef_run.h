#ifndef EDGEFLOW_EF_RUN_H
#define EDGEFLOW_EF_RUN_H

#include <stdint.h>

#include "ef_export.h"
#include "ef_status.h"
#include "ef_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Public lifecycle states of a run. Values are append-only: a new state is
 * added at the end and existing values never change (ADR-0004). */
typedef enum ef_run_state {
    EF_RUN_QUEUED    = 0,
    EF_RUN_RUNNING   = 1,
    EF_RUN_COMPLETED = 2,
    EF_RUN_FAILED    = 3,
    EF_RUN_CANCELLED = 4
} ef_run_state_t;

/* Submits one prediction for asynchronous execution and returns a run handle.
 *
 * The call validates the input against the predictor contract, copies the bytes
 * into EdgeFlow-owned storage, enqueues the work and returns immediately — it
 * never runs inference inline. `*out_run` is set to NULL before validation, so a
 * rejected submission publishes no handle.
 *
 * The caller owns the returned run exactly once and releases it with
 * ef_run_release.
 *
 * Errors: EF_INVALID_ARGUMENT for a null out-pointer, null descriptor, or input
 * that does not match the predictor contract; EF_INVALID_HANDLE for a bad
 * predictor handle; EF_OUT_OF_MEMORY for the input copy;
 * EF_RESOURCE_EXHAUSTED when the submission queue is full;
 * EF_INVALID_STATE when the engine is shutting down. */
EF_API ef_status_t ef_predictor_submit(
    ef_predictor_t* predictor,
    const ef_tensor_desc_t* input,
    ef_run_t** out_run
);

/* Reads the current state without blocking.
 *
 * Errors: EF_INVALID_ARGUMENT for a null out-pointer; EF_INVALID_HANDLE for a
 * null, stale or foreign run handle. */
EF_API ef_status_t ef_run_poll(
    ef_run_t* run,
    ef_run_state_t* out_state
);

/* Blocks the calling thread until the run reaches a terminal state or the
 * timeout expires.
 *
 * A timeout of 0 behaves as an immediate poll; there is no "infinite" sentinel in
 * this ABI. Expiry returns EF_TIMEOUT and leaves the run's state unchanged — the
 * caller stopped waiting, the run did not time out.
 *
 * Returns EF_OK for a completed run, EF_RUNTIME_ERROR for a failed one,
 * EF_CANCELLED for a cancelled one. Do not call this on a UI or JS thread; a
 * binding layer is expected to turn completion into a callback or future. */
EF_API ef_status_t ef_run_wait(
    ef_run_t* run,
    uint32_t timeout_ms
);

/* Requests cancellation and returns without waiting.
 *
 * This is a request, not an interrupt: a prediction already executing runs to
 * completion and its output is discarded. Cancelling a queued run prevents the
 * predictor from being invoked at all. Cancelling an already-cancelled run
 * succeeds; cancelling a completed or failed run reports EF_INVALID_STATE. */
EF_API ef_status_t ef_run_cancel(
    ef_run_t* run
);

/* Returns the run's output as a new caller-owned buffer handle.
 *
 * Only a completed run has a result. Each call creates an independent handle that
 * must be released with ef_buf_release; the underlying bytes are immutable and
 * shared, so releasing one handle does not affect another.
 *
 * Errors: EF_INVALID_ARGUMENT for a null out-pointer; EF_INVALID_HANDLE for a
 * bad run handle; EF_INVALID_STATE while the run has not finished;
 * EF_CANCELLED or EF_RUNTIME_ERROR when the run ended that way. */
EF_API ef_status_t ef_run_result(
    ef_run_t* run,
    ef_buf_t** out_buffer
);

/* Releases the caller's run reference.
 *
 * Never blocks and never waits for the worker: an in-flight submission keeps the
 * run object alive and releases it when it finishes. Output buffers already
 * handed out stay valid. NULL is a no-op that clears the last error. */
EF_API void ef_run_release(
    ef_run_t* run
);

#ifdef __cplusplus
}
#endif

#endif
