#include "edgeflow/edgeflow.h"

#include <cstring>
#include <iostream>

int main() {
    const char* version = ef_version();
    if (version == nullptr || std::strcmp(version, "0.1.0-dev") != 0) {
        std::cerr << "Version test failed\n";
        return 1;
    }

    ef_engine_config_t config{
        sizeof(ef_engine_config_t), EF_ENGINE_CONFIG_VERSION,
        4, "./models", 0};
    ef_engine_t* engine = nullptr;
    if (ef_engine_create(&config, &engine) != EF_OK || engine == nullptr) {
        std::cerr << "Public Engine creation failed: " << ef_last_error_message() << '\n';
        return 2;
    }
    ef_engine_destroy(engine);
    if (std::strcmp(ef_last_error_message(), "") != 0) {
        std::cerr << "Successful destruction left an error message\n";
        return 3;
    }

    engine = reinterpret_cast<ef_engine_t*>(static_cast<uintptr_t>(1));
    if (ef_engine_create(nullptr, &engine) != EF_INVALID_ARGUMENT || engine != nullptr) {
        std::cerr << "Invalid configuration was not rejected transactionally\n";
        return 4;
    }

    ef_engine_destroy(nullptr);
    return 0;
}
