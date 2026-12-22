/* M14-A05/A08 clean C consumer — compiled and run by the release gate.
 * Uses only the public C11 headers and the built core library; proves the
 * additive ABI status 19 and engine lifecycle are usable by an external app.
 */
#include <edgeflow/edgeflow.h>

#include <stdio.h>
#include <string.h>

int main(int argc, char** argv) {
    if (ef_abi_version() != 1u) {
        fprintf(stderr, "unexpected ABI version %u\n", ef_abi_version());
        return 1;
    }
    if (ef_version() == NULL || strstr(ef_version(), "0.1") == NULL) {
        /* version string is informational; do not fail on exact contents */
    }
    const char* busy = ef_status_string(EF_BUSY);
    if (busy == NULL || strcmp(busy, "Busy") != 0) {
        fprintf(stderr, "unexpected EF_BUSY name: %s\n", busy ? busy : "(null)");
        return 1;
    }
    if (strcmp(ef_status_string(EF_UNTRUSTED), "Untrusted") != 0 ||
        strcmp(ef_status_string(EF_STALE), "Stale generation") != 0 ||
        strcmp(ef_status_string(EF_CONFLICT), "Conflict") != 0 ||
        strcmp(ef_status_string(EF_ARCHIVE_REJECTED), "Archive rejected") != 0) {
        fprintf(stderr, "additive status names mismatch\n");
        return 1;
    }
    ef_engine_t* engine = NULL;
    ef_engine_config_t cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg;
    cfg.struct_version = EF_ENGINE_CONFIG_VERSION;
    cfg.max_sessions = 2;
    cfg.storage_root = (argc > 1) ? argv[1] : "models";
    ef_status_t status = ef_engine_create(&cfg, &engine);
    if (status != EF_OK || engine == NULL) {
        fprintf(stderr, "engine create failed: %s (%s)\n", ef_status_string(status),
                ef_last_error_message());
        return 1;
    }
    /* Unknown model must fail with a stable typed status and clear on next success. */
    ef_predictor_t* predictor = NULL;
    status = ef_predictor_create(engine, "m14-absent-model", &predictor);
    if (status != EF_NOT_FOUND || predictor != NULL) {
        fprintf(stderr, "expected EF_NOT_FOUND, got %d\n", status);
        ef_engine_destroy(engine);
        return 1;
    }
    ef_engine_destroy(engine);
    if (ef_engine_create(&cfg, &engine) != EF_OK || engine == NULL) {
        fprintf(stderr, "second engine create failed\n");
        return 1;
    }
    if (ef_last_error_message() == NULL || ef_last_error_message()[0] != '\0') {
        fprintf(stderr, "success did not clear last error\n");
        ef_engine_destroy(engine);
        return 1;
    }
    ef_engine_destroy(engine);
    printf("M14_C_CONSUMER_OK abi=%u version=%s status19=%s\n", ef_abi_version(),
           ef_version(), busy);
    return 0;
}
