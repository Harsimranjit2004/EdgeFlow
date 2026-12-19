#ifndef EDGEFLOW_EF_BUF_H
#define EDGEFLOW_EF_BUF_H
#include "ef_export.h"
#include "ef_types.h"
#include "ef_status.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Copies `size` bytes into EdgeFlow-owned storage. On success the caller owns
 * exactly one reference and must call ef_buf_release exactly once. */
EF_API ef_status_t ef_buf_create(const void* data, size_t size, ef_buf_t** out_buf);

/* Borrowed view, valid until ef_buf_release. Out-params untouched on failure. */
EF_API ef_status_t ef_buf_data(const ef_buf_t* buf, const void** out_data, size_t* out_size);

/* Idempotent-safe: null is a no-op; a stale or foreign handle reports
 * EF_INVALID_HANDLE and does not dereference the pointer. */
EF_API void ef_buf_release(ef_buf_t* buf);

#ifdef __cplusplus
}
#endif
#endif
