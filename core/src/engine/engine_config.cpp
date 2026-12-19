#include "engine_config.h"

#include "../error/error.h"

#include <utility>

namespace edgeflow {

ef_status_t parse_engine_config(
    const ef_engine_config_t* input,
    EngineConfig& output
) {
    if (input == nullptr) {
        return error::set(
            EF_INVALID_ARGUMENT,
            "Engine configuration is null"
        );
    }

    if (
        input->struct_size <
        sizeof(ef_engine_config_t)
    ) {
        return error::set(
            EF_INVALID_ARGUMENT,
            "Engine configuration size is too small"
        );
    }

    if (
        input->struct_version !=
        EF_ENGINE_CONFIG_VERSION
    ) {
        return error::set(
            EF_NOT_SUPPORTED,
            "Unsupported configuration version"
        );
    }

    if (input->max_sessions == 0) {
        return error::set(
            EF_INVALID_ARGUMENT,
            "max_sessions must be greater than zero"
        );
    }

    if (input->storage_root == nullptr) {
        return error::set(
            EF_INVALID_ARGUMENT,
            "storage_root is null"
        );
    }

    if (input->storage_root[0] == '\0') {
        return error::set(
            EF_INVALID_ARGUMENT,
            "storage_root is empty"
        );
    }

    if (input->flags != 0) {
        return error::set(
            EF_NOT_SUPPORTED,
            "Unsupported engine configuration flags"
        );
    }

    EngineConfig parsed;

    parsed.max_sessions = input->max_sessions;
    parsed.storage_root = input->storage_root;
    parsed.flags = input->flags;

    output = std::move(parsed);

    return EF_OK;
}

}
