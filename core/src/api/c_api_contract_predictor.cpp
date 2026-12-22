#include <edgeflow/edgeflow.h>

#include "api/model_handles.h"
#include "contract/contract_engine.h"
#include "contract/predictor_registry.h"
#include "error/error.h"
#include "error/exception_boundary.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

struct ef_predictor_registry {
    unsigned char reserved;
};

namespace {

using edgeflow::predictor::PredictorRegistry;
using edgeflow::predictor::ResolutionPrecheck;

class RegistryStore final {
public:
    ef_predictor_registry_t* add(std::shared_ptr<PredictorRegistry> registry) {
        if (!registry) return nullptr;
        auto token = std::make_unique<ef_predictor_registry>(ef_predictor_registry{0});
        ef_predictor_registry_t* key = token.get();
        std::lock_guard<std::mutex> lock(mutex_);
        registries_.emplace(key, std::move(registry));
        retired_.push_back(std::move(token));
        return key;
    }
    std::shared_ptr<PredictorRegistry> get(const ef_predictor_registry_t* key) const {
        if (key == nullptr) return nullptr;
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = registries_.find(const_cast<ef_predictor_registry_t*>(key));
        return it == registries_.end() ? nullptr : it->second;
    }
    std::shared_ptr<PredictorRegistry> take(ef_predictor_registry_t* key) {
        if (key == nullptr) return nullptr;
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = registries_.find(key);
        if (it == registries_.end()) return nullptr;
        auto registry = std::move(it->second);
        registries_.erase(it);
        return registry;
    }

private:
    mutable std::mutex mutex_;
    std::unordered_map<ef_predictor_registry_t*, std::shared_ptr<PredictorRegistry>> registries_;
    std::vector<std::unique_ptr<ef_predictor_registry>> retired_;
};

RegistryStore& store() {
    static RegistryStore instance;
    return instance;
}

ef_status_t finish_error(ef_status_t status, const ef_contract_error_t& error) {
    if (status != EF_OK) {
        edgeflow::error::set(status,
                             error.message[0] != '\0' ? error.message : "predictor operation failed");
    }
    return status;
}

ef_status_t predictor_fail(ef_contract_error_t* error, ef_status_t status, uint32_t code,
                           const char* field, const char* message) {
    return edgeflow::contract::fail(error, status, EF_CONTRACT_LAYER_PREDICTOR, code, -1, "",
                                    field, message);
}

}  // namespace

extern "C" EF_API ef_status_t ef_predictor_registry_create(
    ef_predictor_registry_t** out_registry, ef_contract_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_contract_error_t error;
        edgeflow::contract::clear_error(&error);
        if (out_registry == nullptr) {
            predictor_fail(&error, EF_INVALID_ARGUMENT,
                           EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, "registry",
                           "predictor registry output pointer is null");
            if (out_error) *out_error = error;
            return finish_error(EF_INVALID_ARGUMENT, error);
        }
        *out_registry = nullptr;
        auto registry = std::make_shared<PredictorRegistry>();
        ef_predictor_registry_t* handle = store().add(registry);
        if (handle == nullptr) {
            predictor_fail(&error, EF_OUT_OF_MEMORY, EF_CONTRACT_ERR_PREDICTOR_FACTORY_FAILED,
                           "registry", "predictor registry handle allocation failed");
            if (out_error) *out_error = error;
            return finish_error(EF_OUT_OF_MEMORY, error);
        }
        *out_registry = handle;
        if (out_error) *out_error = error;
        return EF_OK;
    });
}

extern "C" EF_API void ef_predictor_registry_destroy(ef_predictor_registry_t* registry) {
    (void)edgeflow::error::boundary([&]() -> ef_status_t {
        if (registry != nullptr) (void)store().take(registry);
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_predictor_registry_register_provider(
    ef_predictor_registry_t* registry, const ef_input_provider_info_t* provider,
    ef_contract_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_contract_error_t error;
        edgeflow::contract::clear_error(&error);
        auto reg = store().get(registry);
        if (!reg) {
            predictor_fail(&error, EF_INVALID_HANDLE,
                           EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, "registry",
                           "invalid predictor registry handle");
            if (out_error) *out_error = error;
            return finish_error(EF_INVALID_HANDLE, error);
        }
        if (provider == nullptr) {
            predictor_fail(&error, EF_INVALID_ARGUMENT,
                           EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, "provider",
                           "provider descriptor is null");
            if (out_error) *out_error = error;
            return finish_error(EF_INVALID_ARGUMENT, error);
        }
        const ef_status_t status = reg->register_provider(*provider, &error);
        if (out_error) *out_error = error;
        return finish_error(status, error);
    });
}

extern "C" EF_API ef_status_t ef_predictor_registry_register_spec(
    ef_predictor_registry_t* registry, const ef_predictor_spec_t* spec,
    ef_contract_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_contract_error_t error;
        edgeflow::contract::clear_error(&error);
        auto reg = store().get(registry);
        if (!reg) {
            predictor_fail(&error, EF_INVALID_HANDLE,
                           EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, "registry",
                           "invalid predictor registry handle");
            if (out_error) *out_error = error;
            return finish_error(EF_INVALID_HANDLE, error);
        }
        if (spec == nullptr) {
            predictor_fail(&error, EF_INVALID_ARGUMENT,
                           EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, "spec",
                           "predictor spec is null");
            if (out_error) *out_error = error;
            return finish_error(EF_INVALID_ARGUMENT, error);
        }
        const ef_status_t status = reg->register_spec(*spec, &error);
        if (out_error) *out_error = error;
        return finish_error(status, error);
    });
}

extern "C" EF_API ef_status_t ef_predictor_registry_lookup(
    ef_predictor_registry_t* registry, const char* predictor_id, uint64_t predictor_version,
    ef_predictor_spec_t* out_spec, ef_contract_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_contract_error_t error;
        edgeflow::contract::clear_error(&error);
        auto reg = store().get(registry);
        if (!reg) {
            predictor_fail(&error, EF_INVALID_HANDLE,
                           EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, "registry",
                           "invalid predictor registry handle");
            if (out_error) *out_error = error;
            return finish_error(EF_INVALID_HANDLE, error);
        }
        if (predictor_id == nullptr || out_spec == nullptr ||
            !edgeflow::contract::valid_id(predictor_id, EF_CONTRACT_ID_MAX)) {
            predictor_fail(&error, EF_INVALID_ARGUMENT,
                           EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, "predictor_id",
                           "predictor lookup arguments invalid");
            if (out_error) *out_error = error;
            return finish_error(EF_INVALID_ARGUMENT, error);
        }
        const ef_status_t status = reg->lookup(predictor_id, predictor_version, out_spec, &error);
        if (out_error) *out_error = error;
        return finish_error(status, error);
    });
}

extern "C" EF_API ef_status_t ef_predictor_registry_list(ef_predictor_registry_t* registry,
                                                         ef_predictor_info_t* out_infos,
                                                         uint32_t capacity,
                                                         uint32_t* out_count) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        auto reg = store().get(registry);
        if (!reg) {
            edgeflow::error::set(EF_INVALID_HANDLE, "invalid predictor registry handle");
            return EF_INVALID_HANDLE;
        }
        if (out_count == nullptr || (capacity > 0 && out_infos == nullptr)) {
            edgeflow::error::set(EF_INVALID_ARGUMENT, "predictor list arguments invalid");
            return EF_INVALID_ARGUMENT;
        }
        const auto infos = reg->list();
        *out_count = static_cast<uint32_t>(infos.size());
        const uint32_t copied =
            capacity < infos.size() ? capacity : static_cast<uint32_t>(infos.size());
        for (uint32_t i = 0; i < copied; ++i) {
            out_infos[i] = infos[i];
        }
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_predictor_resolve(
    ef_predictor_registry_t* registry, const char* predictor_id, uint64_t predictor_version,
    ef_model_registry_t* model_registry, const ef_runtime_capabilities_t* capabilities,
    const ef_trust_verdict_report_t* trust_verdict, ef_predictor_resolution_t* out_resolution,
    ef_contract_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_contract_error_t error;
        edgeflow::contract::clear_error(&error);
        if (out_resolution == nullptr) {
            predictor_fail(&error, EF_INVALID_ARGUMENT,
                           EF_CONTRACT_ERR_PREDICTOR_RESOLUTION_INVALID, "resolution",
                           "resolution output pointer is null");
            if (out_error) *out_error = error;
            return finish_error(EF_INVALID_ARGUMENT, error);
        }
        std::memset(out_resolution, 0, sizeof *out_resolution);
        out_resolution->struct_size = sizeof *out_resolution;
        out_resolution->struct_version = EF_PREDICTOR_RESOLUTION_VERSION;
        auto reg = store().get(registry);
        if (!reg) {
            predictor_fail(&error, EF_INVALID_HANDLE,
                           EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, "registry",
                           "invalid predictor registry handle");
            if (out_error) *out_error = error;
            return finish_error(EF_INVALID_HANDLE, error);
        }
        if (predictor_id == nullptr || predictor_version == 0 ||
            !edgeflow::contract::valid_id(predictor_id, EF_CONTRACT_ID_MAX)) {
            predictor_fail(&error, EF_INVALID_ARGUMENT,
                           EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, "predictor_id",
                           "predictor resolve arguments invalid");
            if (out_error) *out_error = error;
            return finish_error(EF_INVALID_ARGUMENT, error);
        }
        auto models = edgeflow::api::acquire_model_registry(model_registry);
        if (!models) {
            predictor_fail(&error, EF_INVALID_HANDLE,
                           EF_CONTRACT_ERR_PREDICTOR_MODEL_MISSING, "model_registry",
                           "invalid model registry handle");
            if (out_error) *out_error = error;
            return finish_error(EF_INVALID_HANDLE, error);
        }
        ResolutionPrecheck pre;
        ef_status_t status = edgeflow::predictor::precheck_resolution(
            *reg, predictor_id, predictor_version, models, capabilities, trust_verdict, &pre,
            &error);
        if (status != EF_OK) {
            if (out_error) *out_error = error;
            return finish_error(status, error);
        }
        /* Exact M3 runtime resolution re-verifies manifest/trust/runtime pin. */
        ef_runtime_resolution_t runtime{};
        runtime.struct_size = sizeof runtime;
        runtime.struct_version = EF_RUNTIME_RESOLUTION_VERSION;
        status = ef_runtime_resolve_model(model_registry, pre.spec.model_id,
                                          pre.spec.model_version, pre.spec.variant,
                                          pre.spec.manifest_digest, capabilities, trust_verdict,
                                          &runtime);
        if (status != EF_OK) {
            uint32_t code = EF_CONTRACT_ERR_PREDICTOR_RUNTIME_INCOMPATIBLE;
            if (status == EF_NOT_FOUND) {
                code = EF_CONTRACT_ERR_PREDICTOR_MODEL_MISSING;
            } else if (status == EF_UNTRUSTED) {
                code = EF_CONTRACT_ERR_PREDICTOR_TRUST_UNVERIFIED;
            } else if (status == EF_STALE) {
                code = EF_CONTRACT_ERR_PREDICTOR_MODEL_STATE;
            }
            predictor_fail(&error, status, code, "runtime_resolution",
                           "M3 runtime resolution rejected the pinned model/runtime dependency");
            if (out_error) *out_error = error;
            return finish_error(status, error);
        }
        if (runtime.verdict != EF_MODEL_VERDICT_COMPATIBLE || runtime.reasons != 0) {
            const bool probe = runtime.verdict == EF_MODEL_VERDICT_PROBE_NEEDED;
            predictor_fail(&error, EF_NOT_SUPPORTED,
                           probe ? EF_CONTRACT_ERR_PREDICTOR_RUNTIME_UNKNOWN
                                 : EF_CONTRACT_ERR_PREDICTOR_RUNTIME_INCOMPATIBLE,
                           "runtime_resolution",
                           probe ? "runtime verdict is probe-needed (unknown capability not supported)"
                                 : "runtime verdict is incompatible with the pinned model");
            if (out_error) *out_error = error;
            return finish_error(EF_NOT_SUPPORTED, error);
        }
        if (pre.spec.required_runtime_id[0] != '\0' &&
            std::strcmp(runtime.runtime_id, pre.spec.required_runtime_id) != 0) {
            predictor_fail(&error, EF_NOT_SUPPORTED,
                           EF_CONTRACT_ERR_PREDICTOR_RUNTIME_CONSTRAINT, "required_runtime_id",
                           "resolved runtime id does not satisfy the spec constraint");
            if (out_error) *out_error = error;
            return finish_error(EF_NOT_SUPPORTED, error);
        }
        if (pre.spec.required_capability_snapshot_key[0] != '\0' &&
            std::strcmp(runtime.snapshot_key, pre.spec.required_capability_snapshot_key) != 0) {
            predictor_fail(&error, EF_STALE, EF_CONTRACT_ERR_PREDICTOR_RUNTIME_CONSTRAINT,
                           "required_capability_snapshot_key",
                           "resolved capability snapshot does not satisfy the spec constraint");
            if (out_error) *out_error = error;
            return finish_error(EF_STALE, error);
        }
        out_resolution->predictor_id[0] = '\0';
        std::snprintf(out_resolution->predictor_id, sizeof out_resolution->predictor_id, "%s",
                      pre.spec.predictor_id);
        out_resolution->predictor_version = pre.spec.predictor_version;
        std::snprintf(out_resolution->model_id, sizeof out_resolution->model_id, "%s",
                      runtime.model_id);
        out_resolution->model_version = runtime.version;
        std::snprintf(out_resolution->variant, sizeof out_resolution->variant, "%s",
                      runtime.variant);
        std::snprintf(out_resolution->manifest_digest, sizeof out_resolution->manifest_digest,
                      "%s", runtime.manifest_digest);
        std::snprintf(out_resolution->artifact_sha256, sizeof out_resolution->artifact_sha256,
                      "%s", runtime.artifact_sha256);
        out_resolution->artifact_bytes = runtime.artifact_bytes;
        out_resolution->model_state = runtime.state;
        out_resolution->model_verdict = runtime.verdict;
        out_resolution->runtime_resolution = runtime;
        out_resolution->trusted = 1;
        std::snprintf(out_resolution->trust_metadata_digest,
                      sizeof out_resolution->trust_metadata_digest, "%s",
                      pre.trust_metadata_digest.c_str());
        std::snprintf(out_resolution->trust_key_id, sizeof out_resolution->trust_key_id, "%s",
                      pre.trust_key_id.c_str());
        std::snprintf(out_resolution->provider_id, sizeof out_resolution->provider_id, "%s",
                      pre.provider.provider_id);
        out_resolution->provider_version = pre.provider.provider_version;
        std::snprintf(out_resolution->input_contract_digest,
                      sizeof out_resolution->input_contract_digest, "%s",
                      pre.input_contract_digest.c_str());
        std::snprintf(out_resolution->output_contract_digest,
                      sizeof out_resolution->output_contract_digest, "%s",
                      pre.output_contract_digest.c_str());
        std::snprintf(out_resolution->model_input_contract_digest,
                      sizeof out_resolution->model_input_contract_digest, "%s",
                      pre.model_input_contract_digest.c_str());
        std::snprintf(out_resolution->model_output_contract_digest,
                      sizeof out_resolution->model_output_contract_digest, "%s",
                      pre.model_output_contract_digest.c_str());
        out_resolution->preprocess_count = pre.spec.preprocess_count;
        for (uint32_t i = 0; i < pre.spec.preprocess_count; ++i) {
            out_resolution->preprocess_ops[i] = pre.spec.preprocess_ops[i];
        }
        out_resolution->postprocess_count = pre.spec.postprocess_count;
        for (uint32_t i = 0; i < pre.spec.postprocess_count; ++i) {
            out_resolution->postprocess_ops[i] = pre.spec.postprocess_ops[i];
        }
        const std::string digest = edgeflow::predictor::resolution_digest_hex(*out_resolution);
        std::snprintf(out_resolution->resolution_digest,
                      sizeof out_resolution->resolution_digest, "%s", digest.c_str());
        status = edgeflow::predictor::validate_resolution_report(*out_resolution, &error);
        if (status != EF_OK) {
            std::memset(out_resolution, 0, sizeof *out_resolution);
            out_resolution->struct_size = sizeof *out_resolution;
            out_resolution->struct_version = EF_PREDICTOR_RESOLUTION_VERSION;
            if (out_error) *out_error = error;
            return finish_error(status, error);
        }
        if (out_error) *out_error = error;
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_predictor_create_from_resolution(
    ef_engine_t* engine, ef_model_registry_t* model_registry,
    const ef_predictor_resolution_t* resolution, ef_predictor_t** out_predictor,
    ef_contract_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_contract_error_t error;
        edgeflow::contract::clear_error(&error);
        if (out_predictor == nullptr) {
            predictor_fail(&error, EF_INVALID_ARGUMENT,
                           EF_CONTRACT_ERR_PREDICTOR_RESOLUTION_INVALID, "predictor",
                           "predictor output pointer is null");
            if (out_error) *out_error = error;
            return finish_error(EF_INVALID_ARGUMENT, error);
        }
        *out_predictor = nullptr;
        if (resolution == nullptr) {
            predictor_fail(&error, EF_INVALID_ARGUMENT,
                           EF_CONTRACT_ERR_PREDICTOR_RESOLUTION_INVALID, "resolution",
                           "resolution pointer is null");
            if (out_error) *out_error = error;
            return finish_error(EF_INVALID_ARGUMENT, error);
        }
        ef_status_t status = edgeflow::predictor::validate_resolution_report(*resolution, &error);
        if (status != EF_OK) {
            if (out_error) *out_error = error;
            return finish_error(status, error);
        }
        status = ef_runtime_predictor_create(engine, model_registry,
                                             &resolution->runtime_resolution, out_predictor);
        if (status != EF_OK) {
            *out_predictor = nullptr;
            predictor_fail(&error, status, EF_CONTRACT_ERR_PREDICTOR_FACTORY_FAILED, "factory",
                           "M3 predictor creation from resolution failed; no predictor created");
            if (out_error) *out_error = error;
            return finish_error(status, error);
        }
        if (out_error) *out_error = error;
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_predictor_spec_serialize(const ef_predictor_spec_t* spec,
                                                          char* out_text, size_t capacity,
                                                          size_t* out_length,
                                                          ef_contract_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_contract_error_t error;
        edgeflow::contract::clear_error(&error);
        const ef_status_t status =
            edgeflow::predictor::serialize_spec(spec, out_text, capacity, out_length, &error);
        if (out_error) *out_error = error;
        return finish_error(status, error);
    });
}

extern "C" EF_API ef_status_t ef_predictor_spec_deserialize(const char* text, size_t length,
                                                            ef_predictor_spec_t* out_spec,
                                                            ef_contract_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_contract_error_t error;
        edgeflow::contract::clear_error(&error);
        const ef_status_t status =
            edgeflow::predictor::deserialize_spec(text, length, out_spec, &error);
        if (out_error) *out_error = error;
        return finish_error(status, error);
    });
}
