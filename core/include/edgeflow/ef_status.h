#ifndef EDGEFLOW_EF_STATUS_H
#define EDGEFLOW_EF_STATUS_H

#include <stdint.h>
#include "ef_export.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef int32_t ef_status_t;

enum {
    EF_OK                   = 0,
    EF_INVALID_ARGUMENT     = 1,
    EF_INVALID_HANDLE       = 2,
    EF_OUT_OF_MEMORY        = 3,
    EF_NOT_FOUND            = 4,
    EF_NOT_SUPPORTED        = 5,
    EF_INVALID_STATE        = 6,
    EF_RESOURCE_EXHAUSTED   = 7,
    EF_CANCELLED            = 8,
    EF_TIMEOUT              = 9,
    EF_RUNTIME_ERROR        = 10,
    EF_INTERNAL_ERROR       = 11,
    /* M1 model management: additive trailing codes (ADR-0018). */
    EF_CONFLICT             = 12,
    EF_PINNED               = 13,
    EF_INTEGRITY            = 14,
    EF_STALE                = 15,
    EF_QUOTA                = 16,
    /* M2 trust & integrity: additive trailing codes (ADR-0019). */
    EF_UNTRUSTED            = 17,
    EF_ARCHIVE_REJECTED     = 18,
    /* M4 sessions & leases: additive trailing code (ADR-0021). */
    EF_BUSY                 = 19,
    EF_ERROR_INVALID_ARGUMENT = EF_INVALID_ARGUMENT,
    EF_ERROR_OUT_OF_MEMORY = EF_OUT_OF_MEMORY
};

EF_API const char* ef_status_string(
    ef_status_t status
);

EF_API const char* ef_last_error_message(void);

#ifdef __cplusplus
}
#endif

#endif
