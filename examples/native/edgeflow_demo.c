#include <stdio.h>
#include <edgeflow/edgeflow.h>

int main(void) {
    printf("EdgeFlow: %s\n", ef_version());

    ef_engine_config_t config = {
        .struct_size = sizeof(ef_engine_config_t),
        .struct_version = EF_ENGINE_CONFIG_VERSION,
        .max_sessions = 4,
        .storage_root = "./models",
        .flags = 0
    };
    ef_engine_t* engine = NULL;
    const ef_status_t status = ef_engine_create(&config, &engine);
    if (status != EF_OK) {
        fprintf(stderr, "Engine creation failed: %s\n", ef_last_error_message());
        return 1;
    }
    if (engine == NULL) return 2;

    printf("Engine created successfully\n");
    ef_engine_destroy(engine);
    printf("Engine destroyed successfully\n");
    return 0;
}
