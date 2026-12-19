/* A11 — the live headers must still describe the frozen v1 layout.
 *
 * The mirror image of test_abi_frozen_v1.c: that file compiles against the frozen
 * copy and proves the library still satisfies it; this one compiles against the
 * current headers and proves they have not drifted from the same literals. A
 * field reorder or rename fails here even before it breaks a caller.
 */
#include <edgeflow/edgeflow.h>

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#if UINTPTR_MAX == 0xFFFFFFFFFFFFFFFFu
_Static_assert(sizeof(ef_engine_config_t) == 32, "live engine config size drifted from v1");
_Static_assert(offsetof(ef_engine_config_t, struct_size) == 0, "live struct_size moved");
_Static_assert(offsetof(ef_engine_config_t, struct_version) == 4, "live struct_version moved");
_Static_assert(offsetof(ef_engine_config_t, max_sessions) == 8, "live max_sessions moved");
_Static_assert(offsetof(ef_engine_config_t, storage_root) == 16, "live storage_root moved");
_Static_assert(offsetof(ef_engine_config_t, flags) == 24, "live flags moved");

_Static_assert(sizeof(ef_tensor_desc_t) == 104, "live tensor descriptor size drifted from v1");
_Static_assert(offsetof(ef_tensor_desc_t, dtype) == 8, "live descriptor dtype moved");
_Static_assert(offsetof(ef_tensor_desc_t, rank) == 12, "live descriptor rank moved");
_Static_assert(offsetof(ef_tensor_desc_t, shape) == 16, "live descriptor shape moved");
_Static_assert(offsetof(ef_tensor_desc_t, flags) == 80, "live descriptor flags moved");
_Static_assert(offsetof(ef_tensor_desc_t, data) == 88, "live descriptor data moved");
_Static_assert(offsetof(ef_tensor_desc_t, data_size) == 96, "live descriptor data_size moved");
#endif

/* Every handle type stays opaque: pointer-sized, never a complete type. */
_Static_assert(sizeof(ef_engine_t*) == sizeof(void*), "engine handle is not a pointer");
_Static_assert(sizeof(ef_predictor_t*) == sizeof(void*), "predictor handle is not a pointer");
_Static_assert(sizeof(ef_run_t*) == sizeof(void*), "run handle is not a pointer");
_Static_assert(sizeof(ef_buf_t*) == sizeof(void*), "buffer handle is not a pointer");

_Static_assert(EF_ABI_VERSION == 1u, "ABI version constant drifted");
_Static_assert(EF_RUN_CANCELLED == 4, "run state values drifted");
_Static_assert(EF_INTERNAL_ERROR == 11, "status values drifted");

int main(void) {
    printf("Live headers agree with the frozen v1 layout\n");
    return 0;
}
