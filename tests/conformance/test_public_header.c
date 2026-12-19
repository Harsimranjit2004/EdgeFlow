#include <edgeflow/edgeflow.h>
#include <string.h>
#include <stddef.h>

_Static_assert(offsetof(ef_engine_config_t, struct_size) == 0,
               "C config struct_size offset changed");
_Static_assert(offsetof(ef_engine_config_t, struct_version) == sizeof(uint32_t),
               "C config struct_version offset changed");
_Static_assert(offsetof(ef_engine_config_t, max_sessions) == 2 * sizeof(uint32_t),
               "C config max_sessions offset changed");
_Static_assert(offsetof(ef_engine_config_t, storage_root) >= 3 * sizeof(uint32_t),
               "C config storage_root offset is invalid");
_Static_assert(offsetof(ef_engine_config_t, flags) >=
                   offsetof(ef_engine_config_t, storage_root) + sizeof(const char*),
               "C config flags offset is invalid");
_Static_assert(sizeof(ef_engine_config_t) >=
                   offsetof(ef_engine_config_t, flags) + sizeof(uint32_t),
               "C config structure size is invalid");

int main(void) {
    const char* version = ef_version();
    if (version == NULL || strcmp(version, "0.1.0-dev") != 0) {
        return 1;
    }

    if (strcmp(ef_status_string(EF_OK), "Success") != 0 ||
        strcmp(ef_status_string(EF_INVALID_ARGUMENT), "Invalid argument") != 0 ||
        strcmp(ef_status_string((ef_status_t)9876), "Unknown status") != 0) {
        return 2;
    }

    const char* error = ef_last_error_message();
    if (error == NULL) {
        return 3;
    }

    return 0;
}
