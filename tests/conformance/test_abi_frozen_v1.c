/* A11 — frozen v1 contract.
 *
 * This translation unit is compiled against a byte-for-byte copy of the v1 public
 * headers (tests/conformance/frozen_v1) and linked against the current library.
 * If a symbol is removed, renamed, or its parameters change, this file stops
 * linking. If a struct is reordered, these literal offsets stop matching.
 *
 * When a breaking change is actually intended: bump EF_ABI_VERSION, refresh
 * frozen_v1 from core/include/edgeflow, and update the literals here — that is the
 * point at which a reviewer is forced to notice.
 */
#include <edgeflow/edgeflow.h>

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#if UINTPTR_MAX == 0xFFFFFFFFFFFFFFFFu
_Static_assert(sizeof(ef_engine_config_t) == 32, "v1 engine config size changed");
_Static_assert(offsetof(ef_engine_config_t, struct_size) == 0, "v1 struct_size moved");
_Static_assert(offsetof(ef_engine_config_t, struct_version) == 4, "v1 struct_version moved");
_Static_assert(offsetof(ef_engine_config_t, max_sessions) == 8, "v1 max_sessions moved");
_Static_assert(offsetof(ef_engine_config_t, storage_root) == 16, "v1 storage_root moved");
_Static_assert(offsetof(ef_engine_config_t, flags) == 24, "v1 flags moved");

_Static_assert(sizeof(ef_tensor_desc_t) == 104, "v1 tensor descriptor size changed");
_Static_assert(offsetof(ef_tensor_desc_t, struct_size) == 0, "v1 descriptor struct_size moved");
_Static_assert(offsetof(ef_tensor_desc_t, dtype) == 8, "v1 descriptor dtype moved");
_Static_assert(offsetof(ef_tensor_desc_t, rank) == 12, "v1 descriptor rank moved");
_Static_assert(offsetof(ef_tensor_desc_t, shape) == 16, "v1 descriptor shape moved");
_Static_assert(offsetof(ef_tensor_desc_t, flags) == 80, "v1 descriptor flags moved");
_Static_assert(offsetof(ef_tensor_desc_t, data) == 88, "v1 descriptor data moved");
_Static_assert(offsetof(ef_tensor_desc_t, data_size) == 96, "v1 descriptor data_size moved");
#endif

_Static_assert(EF_ABI_VERSION == 1u, "frozen headers must still declare ABI 1");
_Static_assert(EF_MAX_TENSOR_RANK == 8u, "v1 rank limit changed");
_Static_assert(EF_ENGINE_CONFIG_VERSION == 1u, "v1 config struct version changed");
_Static_assert(EF_TENSOR_DESC_VERSION == 1u, "v1 descriptor struct version changed");

/* Status values are append-only; existing numbers must never move. */
_Static_assert(EF_OK == 0, "v1 status EF_OK changed");
_Static_assert(EF_INVALID_ARGUMENT == 1, "v1 status EF_INVALID_ARGUMENT changed");
_Static_assert(EF_INVALID_HANDLE == 2, "v1 status EF_INVALID_HANDLE changed");
_Static_assert(EF_OUT_OF_MEMORY == 3, "v1 status EF_OUT_OF_MEMORY changed");
_Static_assert(EF_NOT_FOUND == 4, "v1 status EF_NOT_FOUND changed");
_Static_assert(EF_NOT_SUPPORTED == 5, "v1 status EF_NOT_SUPPORTED changed");
_Static_assert(EF_INVALID_STATE == 6, "v1 status EF_INVALID_STATE changed");
_Static_assert(EF_RESOURCE_EXHAUSTED == 7, "v1 status EF_RESOURCE_EXHAUSTED changed");
_Static_assert(EF_CANCELLED == 8, "v1 status EF_CANCELLED changed");
_Static_assert(EF_TIMEOUT == 9, "v1 status EF_TIMEOUT changed");
_Static_assert(EF_RUNTIME_ERROR == 10, "v1 status EF_RUNTIME_ERROR changed");
_Static_assert(EF_INTERNAL_ERROR == 11, "v1 status EF_INTERNAL_ERROR changed");

_Static_assert(EF_RUN_QUEUED == 0, "v1 run state changed");
_Static_assert(EF_RUN_RUNNING == 1, "v1 run state changed");
_Static_assert(EF_RUN_COMPLETED == 2, "v1 run state changed");
_Static_assert(EF_RUN_FAILED == 3, "v1 run state changed");
_Static_assert(EF_RUN_CANCELLED == 4, "v1 run state changed");

static int fail(int code, const char* what) {
    fprintf(stderr, "FAIL %d: %s\n", code, what);
    return code;
}

int main(void) {
    if (ef_abi_version() != 1u) {
        return fail(1, "loaded library does not implement ABI version 1");
    }

    const char* version = ef_version();
    if (version == NULL || version[0] == '\0') {
        return fail(2, "ef_version returned nothing");
    }

    if (strcmp(ef_status_string(EF_TIMEOUT), "Timeout") != 0) {
        return fail(3, "ef_status_string changed for a frozen value");
    }

    /* The frozen v1 struct must still drive a real engine. */
    ef_engine_config_t config = {
        sizeof(ef_engine_config_t), EF_ENGINE_CONFIG_VERSION, 2, "./models", 0
    };
    ef_engine_t* engine = NULL;
    if (ef_engine_create(&config, &engine) != EF_OK || engine == NULL) {
        return fail(4, "a v1-built caller could not create an engine");
    }
    ef_engine_destroy(engine);

    printf("Frozen v1 ABI compatibility passed: symbols, layout and version\n");
    return 0;
}
