#include <edgeflow/edgeflow.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static ef_engine_config_t make_config(const char* storage_root) {
    ef_engine_config_t config = {
        .struct_size = sizeof(ef_engine_config_t),
        .struct_version = EF_ENGINE_CONFIG_VERSION,
        .max_sessions = 4,
        .storage_root = storage_root,
        .flags = 0
    };
    return config;
}

int main(void) {
    ef_engine_config_t config = make_config("./models");
    ef_engine_t* engine = (ef_engine_t*)(uintptr_t)1;
    if (ef_engine_create(&config, NULL) != EF_INVALID_ARGUMENT) return 1;
    if (ef_engine_create(NULL, &engine) != EF_INVALID_ARGUMENT || engine != NULL) return 2;

    ef_engine_config_t bad = config;
    bad.max_sessions = 0;
    engine = (ef_engine_t*)(uintptr_t)1;
    if (ef_engine_create(&bad, &engine) != EF_INVALID_ARGUMENT || engine != NULL) return 3;

    ef_engine_t* first = NULL;
    ef_engine_t* second = NULL;
    if (ef_engine_create(&config, &first) != EF_OK || first == NULL) return 4;
    if (ef_engine_create(&config, &second) != EF_OK || second == NULL || first == second) return 5;
    ef_engine_destroy(first);
    if (ef_last_error_message()[0] != '\0') return 6;
    ef_engine_destroy(first);
    if (ef_last_error_message()[0] == '\0') return 7;
    ef_engine_destroy(second);

    ef_engine_t* unknown = (ef_engine_t*)(uintptr_t)0x12345;
    ef_engine_destroy(unknown);
    if (ef_last_error_message() == NULL || ef_last_error_message()[0] == '\0') return 8;
    ef_engine_destroy(NULL);
    if (ef_last_error_message()[0] != '\0') return 9;

    enum { kCycles = 1000 };
    ef_engine_t** handles = (ef_engine_t**)calloc(kCycles, sizeof(*handles));
    if (handles == NULL) return 10;
    for (int i = 0; i < kCycles; ++i) {
        if (ef_engine_create(&config, &handles[i]) != EF_OK || handles[i] == NULL) {
            free(handles);
            return 11;
        }
        if (i > 0 && handles[i] == handles[i - 1]) {
            free(handles);
            return 12;
        }
        ef_engine_destroy(handles[i]);
    }
    free(handles);
    printf("Completed %d same-process Engine lifecycle cycles\n", kCycles);
    return 0;
}
