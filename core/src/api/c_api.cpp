#include <edgeflow/edgeflow.h>
#include <edgeflow/ef_status.h>

#include "api/handle_registry.h"
#include "engine/engine.h"
#include "engine/engine_config.h"
#include "engine/version.h"
#include "error/error.h"
#include "error/exception_boundary.h"

#include <memory>
#include <utility>

extern "C" EF_API const char* ef_version(void) {
    return edgeflow::version();
}

extern "C" EF_API uint32_t ef_abi_version(void) {
    return EF_ABI_VERSION;
}

extern "C" EF_API ef_status_t ef_engine_create(
    const ef_engine_config_t* config,
    ef_engine_t** out_engine
) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_engine == nullptr) {
            return edgeflow::error::set(
                EF_INVALID_ARGUMENT,
                "Output engine pointer is null");
        }
        *out_engine = nullptr;

        edgeflow::EngineConfig parsed;
        const ef_status_t status = edgeflow::parse_engine_config(config, parsed);
        if (status != EF_OK) return status;

        auto engine = std::make_shared<edgeflow::Engine>(std::move(parsed));
        ef_engine_t* handle = edgeflow::api::register_engine(std::move(engine));
        if (handle == nullptr) {
            return edgeflow::error::set(
                EF_INTERNAL_ERROR,
                "Engine registration failed");
        }
        *out_engine = handle;
        return EF_OK;
    });
}

extern "C" EF_API void ef_engine_destroy(ef_engine_t* engine) {
    (void)edgeflow::error::boundary([&]() -> ef_status_t {
        if (engine == nullptr) return EF_OK;
        if (!edgeflow::api::release_engine(engine)) {
            return edgeflow::error::set(
                EF_INVALID_HANDLE,
                "Invalid or released engine handle");
        }
        return EF_OK;
    });
}
extern "C" EF_API const char* ef_status_string(
    ef_status_t status
) {
    return edgeflow::error::status_string(status);
}

extern "C" EF_API const char*
ef_last_error_message(void) {
    return edgeflow::error::message();
}
