#ifndef EDGEFLOW_EF_CORE_H
#define EDGEFLOW_EF_CORE_H

#include "ef_export.h"
#include "ef_types.h"
#include "ef_status.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Major ABI revision of this library. Incremented only for a breaking change:
 * removed or renamed symbols, reordered struct fields, or reused enum values.
 * Additive changes (new symbols, new trailing struct fields, new trailing enum
 * values) keep this number and only bump struct_version where a struct grew.
 * See docs/decisions/ADR-0004-abi-versioning-policy.md. */
#define EF_ABI_VERSION 1u

/* Returns EF_ABI_VERSION of the library actually loaded. A caller can compare it
 * with the constant it compiled against to detect a mismatched deployment. */
EF_API uint32_t ef_abi_version(void);

/* Returns a library-owned, null-terminated version string. The pointer remains
 * valid while the EdgeFlow library is loaded and must not be modified/freed. */
EF_API const char* ef_version(void);
EF_API ef_status_t ef_engine_create(
    const ef_engine_config_t* config,
    ef_engine_t** out_engine
);

EF_API void ef_engine_destroy(
    ef_engine_t* engine
);
#ifdef __cplusplus
}
#endif

#endif
