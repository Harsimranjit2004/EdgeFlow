#include "contract/predictor_registry.h"

#include "model/model_manifest.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <limits>
#include <sstream>

namespace edgeflow::predictor {

namespace {

void copy_token(char* dest, size_t capacity, const char* src) {
    if (capacity == 0) return;
    std::snprintf(dest, capacity, "%s", src == nullptr ? "" : src);
}

bool parse_u64(const std::string& text, uint64_t* out) {
    if (text.empty()) return false;
    uint64_t value = 0;
    for (char c : text) {
        if (c < '0' || c > '9') return false;
        const uint64_t digit = static_cast<uint64_t>(c - '0');
        if (value > (std::numeric_limits<uint64_t>::max() - digit) / 10) return false;
        value = value * 10 + digit;
    }
    *out = value;
    return true;
}

bool parse_i64(const std::string& text, int64_t* out) {
    if (text.empty()) return false;
    bool negative = false;
    size_t pos = 0;
    if (text[0] == '-') {
        negative = true;
        pos = 1;
        if (pos == text.size()) return false;
    }
    uint64_t magnitude = 0;
    for (; pos < text.size(); ++pos) {
        const char c = text[pos];
        if (c < '0' || c > '9') return false;
        const uint64_t digit = static_cast<uint64_t>(c - '0');
        if (magnitude > (std::numeric_limits<uint64_t>::max() - digit) / 10) return false;
        magnitude = magnitude * 10 + digit;
    }
    if (negative) {
        if (magnitude > static_cast<uint64_t>(std::numeric_limits<int64_t>::max()) + 1ull)
            return false;
        *out = magnitude == static_cast<uint64_t>(std::numeric_limits<int64_t>::max()) + 1ull
                   ? std::numeric_limits<int64_t>::min()
                   : -static_cast<int64_t>(magnitude);
        return true;
    }
    if (magnitude > static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) return false;
    *out = static_cast<int64_t>(magnitude);
    return true;
}

ef_status_t validate_one_sided_contract(const ef_contract_t& contract, bool input_side,
                                        uint32_t min_ports, uint32_t max_ports,
                                        const char* field, ef_contract_error_t* error) {
    ef_status_t status = contract::validate_contract(&contract, error);
    if (status != EF_OK) return status;
    const uint32_t count = input_side ? contract.input_count : contract.output_count;
    const uint32_t opposite = input_side ? contract.output_count : contract.input_count;
    if (opposite != 0 || count < min_ports || count > max_ports) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, -1, "", field,
                              "contract must be a one-sided port bundle within bounds");
    }
    return EF_OK;
}

ef_status_t chain_or_error(const ef_contract_tensor_t* provided, uint32_t provided_count,
                           const ef_contract_tensor_t* required, uint32_t required_count,
                           const char* field, ef_contract_error_t* error) {
    if (!contract::tensor_lists_chain_compatible(provided, provided_count, required,
                                                 required_count)) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_OPERATION_CHAIN, -1, "", field,
                              "adjacent contract boundaries are incompatible (dtype/layout/semantic/shape)");
    }
    return EF_OK;
}

ef_status_t validate_chain(const ef_predictor_spec_t& spec,
                           const ef_input_provider_info_t& provider,
                           ef_contract_error_t* error) {
    /* Caller-facing input boundary must exactly match the provider output. */
    if (!contract::tensor_lists_equal(provider.output_contract.outputs,
                                      provider.output_contract.output_count,
                                      spec.input_contract.inputs,
                                      spec.input_contract.input_count)) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_PROVIDER_CONTRACT, -1, "", "provider",
                              "provider output contract does not match predictor input contract");
    }
    ef_contract_tensor_t current[EF_CONTRACT_MAX_PORTS];
    uint32_t current_count = provider.output_contract.output_count;
    for (uint32_t i = 0; i < current_count; ++i) {
        current[i] = provider.output_contract.outputs[i];
    }
    for (uint32_t i = 0; i < spec.preprocess_count; ++i) {
        const auto& ref = spec.preprocess_ops[i];
        ef_operation_desc_t desc{};
        ef_status_t status =
            contract::describe_operation(ref.operation_id, ref.operation_version, &desc, error);
        if (status != EF_OK) return status;
        status = chain_or_error(current, current_count, desc.input_contract.inputs,
                                desc.input_contract.input_count, "preprocess_ops", error);
        if (status != EF_OK) return status;
        current_count = desc.output_contract.output_count;
        for (uint32_t p = 0; p < current_count; ++p) {
            current[p] = desc.output_contract.outputs[p];
        }
    }
    ef_status_t status;
    if (spec.preprocess_count == 0) {
        if (!contract::tensor_lists_equal(spec.input_contract.inputs,
                                          spec.input_contract.input_count,
                                          spec.model_input_contract.inputs,
                                          spec.model_input_contract.input_count)) {
            return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                                  EF_CONTRACT_ERR_PREDICTOR_OPERATION_CHAIN, -1, "",
                                  "model_input_contract",
                                  "input contract and model input contract differ without declared preprocessing");
        }
    } else {
        status = chain_or_error(current, current_count, spec.model_input_contract.inputs,
                                spec.model_input_contract.input_count, "model_input_contract",
                                error);
        if (status != EF_OK) return status;
    }

    /* Postprocess chain: model output -> declared ops -> caller-facing output. */
    current_count = spec.model_output_contract.output_count;
    for (uint32_t i = 0; i < current_count; ++i) {
        current[i] = spec.model_output_contract.outputs[i];
    }
    for (uint32_t i = 0; i < spec.postprocess_count; ++i) {
        const auto& ref = spec.postprocess_ops[i];
        ef_operation_desc_t desc{};
        status = contract::describe_operation(ref.operation_id, ref.operation_version, &desc, error);
        if (status != EF_OK) return status;
        status = chain_or_error(current, current_count, desc.input_contract.inputs,
                                desc.input_contract.input_count, "postprocess_ops", error);
        if (status != EF_OK) return status;
        current_count = desc.output_contract.output_count;
        for (uint32_t p = 0; p < current_count; ++p) {
            current[p] = desc.output_contract.outputs[p];
        }
    }
    if (spec.postprocess_count == 0) {
        if (!contract::tensor_lists_equal(spec.model_output_contract.outputs,
                                          spec.model_output_contract.output_count,
                                          spec.output_contract.outputs,
                                          spec.output_contract.output_count)) {
            return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                                  EF_CONTRACT_ERR_PREDICTOR_OPERATION_CHAIN, -1, "",
                                  "output_contract",
                                  "model output contract and output contract differ without declared postprocessing");
        }
    } else {
        status = chain_or_error(current, current_count, spec.output_contract.outputs,
                                spec.output_contract.output_count, "output_contract", error);
        if (status != EF_OK) return status;
    }
    return EF_OK;
}

}  // namespace

ef_status_t validate_provider(const ef_input_provider_info_t& provider, ef_contract_error_t* error) {
    contract::clear_error(error);
    if (provider.struct_size != sizeof(provider) ||
        provider.struct_version != EF_INPUT_PROVIDER_INFO_VERSION || provider.flags != 0) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, -1, "", "provider",
                              "provider descriptor struct size/version/flags invalid");
    }
    if (!contract::valid_id(provider.provider_id, EF_CONTRACT_ID_MAX) ||
        provider.provider_version == 0) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, -1, "", "provider_id",
                              "provider id/version is invalid");
    }
    return validate_one_sided_contract(provider.output_contract, false, 1, EF_CONTRACT_MAX_PORTS,
                                       "provider.output_contract", error);
}

ef_status_t validate_predictor_spec(const ef_predictor_spec_t& spec, ef_contract_error_t* error) {
    contract::clear_error(error);
    if (spec.struct_size != sizeof(spec) || spec.struct_version != EF_PREDICTOR_SPEC_VERSION ||
        spec.flags != 0) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, -1, "", "spec",
                              "predictor spec struct size/version/flags invalid");
    }
    if (!contract::valid_id(spec.predictor_id, EF_CONTRACT_ID_MAX) || spec.predictor_version == 0) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, -1, "", "predictor_id",
                              "predictor id/version is invalid");
    }
    if (!contract::valid_id(spec.model_id, EF_MODEL_ID_MAX) || spec.model_version <= 0 ||
        !contract::valid_token(spec.variant, EF_MODEL_VARIANT_MAX)) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, -1, "", "model",
                              "model id/version/variant pin is invalid");
    }
    if (!contract::valid_digest_hex(spec.manifest_digest)) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, -1, "", "manifest_digest",
                              "exact model manifest digest pin is required");
    }
    if (!contract::valid_id(spec.provider_id, EF_CONTRACT_ID_MAX) ||
        spec.provider_version == 0) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, -1, "", "provider_id",
                              "provider id/version declaration is invalid");
    }
    ef_status_t status = validate_one_sided_contract(spec.input_contract, true, 1,
                                                     EF_CONTRACT_MAX_PORTS, "input_contract",
                                                     error);
    if (status != EF_OK) return status;
    status = validate_one_sided_contract(spec.output_contract, false, 1, EF_CONTRACT_MAX_PORTS,
                                         "output_contract", error);
    if (status != EF_OK) return status;
    status = validate_one_sided_contract(spec.model_input_contract, true, 1, 1,
                                         "model_input_contract", error);
    if (status != EF_OK) return status;
    status = validate_one_sided_contract(spec.model_output_contract, false, 1, 1,
                                         "model_output_contract", error);
    if (status != EF_OK) return status;
    if (spec.preprocess_count > EF_PREDICTOR_MAX_OPS ||
        spec.postprocess_count > EF_PREDICTOR_MAX_OPS) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, -1, "", "operation_refs",
                              "operation reference count exceeds bound");
    }
    for (uint32_t i = 0; i < spec.preprocess_count; ++i) {
        const auto& ref = spec.preprocess_ops[i];
        if (!contract::valid_id(ref.operation_id, EF_CONTRACT_OP_ID_MAX) ||
            ref.operation_version == 0) {
            return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                                  EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, static_cast<int>(i), "",
                                  "preprocess_ops", "preprocess operation reference is invalid");
        }
    }
    for (uint32_t i = 0; i < spec.postprocess_count; ++i) {
        const auto& ref = spec.postprocess_ops[i];
        if (!contract::valid_id(ref.operation_id, EF_CONTRACT_OP_ID_MAX) ||
            ref.operation_version == 0) {
            return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                                  EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, static_cast<int>(i), "",
                                  "postprocess_ops", "postprocess operation reference is invalid");
        }
    }
    if (spec.required_runtime_id[0] != '\0' &&
        !contract::valid_token(spec.required_runtime_id, EF_RUNTIME_ID_MAX)) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, -1, "", "required_runtime_id",
                              "required runtime id constraint is invalid");
    }
    if (spec.required_capability_snapshot_key[0] != '\0' &&
        !contract::valid_digest_hex(spec.required_capability_snapshot_key)) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, -1, "",
                              "required_capability_snapshot_key",
                              "required capability snapshot key is invalid");
    }
    return EF_OK;
}

ef_status_t PredictorRegistry::register_provider(const ef_input_provider_info_t& provider,
                                                 ef_contract_error_t* error) {
    ef_status_t status = validate_provider(provider, error);
    if (status != EF_OK) return status;
    std::lock_guard<std::mutex> lock(mutex_);
    const auto key = std::make_pair(std::string(provider.provider_id), provider.provider_version);
    if (providers_.count(key)) {
        return contract::fail(error, EF_CONFLICT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_PROVIDER_DUPLICATE, -1, "",
                              "provider_id", "provider id/version already registered");
    }
    providers_[key] = provider;
    return EF_OK;
}

ef_status_t PredictorRegistry::register_spec(const ef_predictor_spec_t& spec,
                                             ef_contract_error_t* error) {
    ef_status_t status = validate_predictor_spec(spec, error);
    if (status != EF_OK) return status;
    std::lock_guard<std::mutex> lock(mutex_);
    const auto key = std::make_pair(std::string(spec.predictor_id), spec.predictor_version);
    if (specs_.count(key)) {
        return contract::fail(error, EF_CONFLICT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_DUPLICATE, -1, "", "predictor_id",
                              "predictor id/version already registered (immutable specs)");
    }
    specs_[key] = spec;
    return EF_OK;
}

ef_status_t PredictorRegistry::lookup(const std::string& id, uint64_t version,
                                      ef_predictor_spec_t* out_spec,
                                      ef_contract_error_t* error) const {
    contract::clear_error(error);
    if (out_spec == nullptr) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, -1, "", "spec",
                              "predictor spec output pointer is null");
    }
    std::memset(out_spec, 0, sizeof *out_spec);
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = specs_.find({id, version});
    if (it == specs_.end()) {
        return contract::fail(error, EF_NOT_FOUND, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_MISSING, -1, "", "predictor_id",
                              "predictor id/version is not registered");
    }
    *out_spec = it->second;
    return EF_OK;
}

bool PredictorRegistry::lookup_provider(const std::string& id, uint64_t version,
                                        ef_input_provider_info_t* out_provider) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = providers_.find({id, version});
    if (it == providers_.end()) return false;
    if (out_provider != nullptr) *out_provider = it->second;
    return true;
}

std::vector<ef_predictor_info_t> PredictorRegistry::list() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<ef_predictor_info_t> result;
    for (const auto& kv : specs_) {
        ef_predictor_info_t info{};
        info.struct_size = sizeof info;
        info.struct_version = EF_PREDICTOR_INFO_VERSION;
        copy_token(info.predictor_id, sizeof info.predictor_id, kv.first.first.c_str());
        info.predictor_version = kv.first.second;
        info.flags = 0;
        result.push_back(info);
    }
    return result;
}

ef_status_t precheck_resolution(const PredictorRegistry& registry, const std::string& id,
                                uint64_t version,
                                const std::shared_ptr<model::ModelRegistry>& models,
                                const ef_runtime_capabilities_t* capabilities,
                                const ef_trust_verdict_report_t* trust_verdict,
                                ResolutionPrecheck* out, ef_contract_error_t* error) {
    contract::clear_error(error);
    if (out == nullptr) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_RESOLUTION_INVALID, -1, "", "resolution",
                              "resolution output pointer is null");
    }
    *out = ResolutionPrecheck{};
    ef_predictor_spec_t spec;
    ef_status_t status = registry.lookup(id, version, &spec, error);
    if (status != EF_OK) return status;
    status = validate_predictor_spec(spec, error);
    if (status != EF_OK) return status;
    out->spec = spec;

    /* Exact provider dependency and exact contract match. */
    ef_input_provider_info_t provider{};
    if (!registry.lookup_provider(spec.provider_id, spec.provider_version, &provider)) {
        return contract::fail(error, EF_NOT_FOUND, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_PROVIDER_MISSING, -1, "", "provider_id",
                              "declared input provider id/version is not registered");
    }
    status = validate_provider(provider, error);
    if (status != EF_OK) return status;
    out->provider = provider;

    /* Trust verdict must be trusted for the exact manifest digest. */
    if (trust_verdict == nullptr || trust_verdict->struct_size != sizeof(*trust_verdict) ||
        trust_verdict->struct_version != EF_TRUST_VERDICT_VERSION) {
        return contract::fail(error, EF_UNTRUSTED, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_TRUST_UNVERIFIED, -1, "", "trust_verdict",
                              "trust verdict report is missing or malformed");
    }
    if (trust_verdict->verdict != EF_TRUST_VERDICT_TRUSTED) {
        return contract::fail(error, EF_UNTRUSTED, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_TRUST_UNVERIFIED, -1, "", "trust_verdict",
                              "model manifest is not trusted by M2 verdict");
    }
    if (std::strcmp(trust_verdict->manifest_digest, spec.manifest_digest) != 0) {
        return contract::fail(error, EF_UNTRUSTED, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_TRUST_MISMATCH, -1, "", "manifest_digest",
                              "trust verdict digest does not match the exact model pin");
    }

    /* Layer 3: exact contract runtime compatibility against the snapshot. */
    if (capabilities == nullptr) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_RUNTIME_UNKNOWN, -1, "", "capabilities",
                              "runtime capability snapshot is required");
    }
    ef_contract_error_t contract_error;
    status = contract::validate_contract_runtime(&spec.model_input_contract, capabilities,
                                                 &contract_error);
    if (status == EF_OK) {
        status = contract::validate_contract_runtime(&spec.model_output_contract, capabilities,
                                                     &contract_error);
    }
    if (status != EF_OK) {
        const bool unknown = contract_error.code == EF_CONTRACT_ERR_RUNTIME_UNKNOWN_CAPABILITY;
        return contract::fail(error, unknown ? EF_NOT_SUPPORTED : status,
                              EF_CONTRACT_LAYER_PREDICTOR,
                              unknown ? EF_CONTRACT_ERR_PREDICTOR_RUNTIME_UNKNOWN
                                      : EF_CONTRACT_ERR_PREDICTOR_RUNTIME_INCOMPATIBLE,
                              contract_error.port_index, "", "runtime_capabilities",
                              unknown ? "runtime capability is unknown/probe-needed"
                                      : "runtime capability does not support model contract");
    }

    /* Model record exact lookup and manifest contract mapping. */
    if (!models) {
        return contract::fail(error, EF_INVALID_HANDLE, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_MODEL_MISSING, -1, "", "model_registry",
                              "model registry handle is invalid");
    }
    model::Record record;
    std::string lookup_error;
    status =
        models->lookup(spec.model_id, spec.model_version, spec.variant, &record, &lookup_error);
    if (status != EF_OK) {
        return contract::fail(error, status == EF_NOT_FOUND ? EF_NOT_FOUND : status,
                              EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_MODEL_MISSING, -1, "", "model_id",
                              "exact model/version/variant is not in the model registry");
    }
    if (record.manifest.digest != spec.manifest_digest) {
        return contract::fail(error, EF_UNTRUSTED, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_MODEL_DIGEST, -1, "", "manifest_digest",
                              "model registry record digest does not match the predictor pin");
    }
    if (record.state != EF_MODEL_STATE_INSTALLED) {
        return contract::fail(error, EF_NOT_FOUND, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_MODEL_STATE, -1, "", "model_state",
                              "model is not installed in the registry");
    }
    if (!contract::tensor_matches_manifest_input(spec.model_input_contract.inputs[0],
                                                 static_cast<uint32_t>(record.manifest.input.dtype),
                                                 record.manifest.input.rank,
                                                 record.manifest.input.dimensions) ||
        !contract::tensor_matches_manifest_input(
            spec.model_output_contract.outputs[0],
            static_cast<uint32_t>(record.manifest.output.dtype), record.manifest.output.rank,
            record.manifest.output.dimensions)) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_MODEL_CONTRACT, -1, "", "contracts",
                              "predictor model contracts do not match manifest I/O dtype/rank/shape");
    }
    const model::ArtifactData* primary =
        record.manifest.artifacts.empty() ? nullptr : &record.manifest.artifacts[0];
    if (primary == nullptr || primary->sha256.size() != EF_MODEL_DIGEST_HEX) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_MODEL_STATE, -1, "", "artifact",
                              "model record has no valid primary artifact identity");
    }

    /* Provider + operation contract chain compatibility. */
    status = validate_chain(spec, provider, error);
    if (status != EF_OK) return status;

    out->model_manifest_digest = record.manifest.digest;
    out->artifact_sha256 = primary->sha256;
    out->artifact_bytes = primary->size_bytes;
    out->model_state = record.state;
    out->trust_metadata_digest = trust_verdict->metadata_digest;
    out->trust_key_id = trust_verdict->key_id;
    out->input_contract_digest = contract::contract_digest_hex(spec.input_contract);
    out->output_contract_digest = contract::contract_digest_hex(spec.output_contract);
    out->model_input_contract_digest = contract::contract_digest_hex(spec.model_input_contract);
    out->model_output_contract_digest = contract::contract_digest_hex(spec.model_output_contract);
    return EF_OK;
}

std::string resolution_digest_hex(const ef_predictor_resolution_t& r) {
    std::ostringstream out;
    out << "edgeflow.predictor.resolution.v1\n";
    out << "predictor=" << r.predictor_id << "@" << r.predictor_version << "\n";
    out << "model=" << r.model_id << "|" << r.model_version << "|" << r.variant << "|"
        << r.manifest_digest << "|" << r.artifact_sha256 << "|" << r.artifact_bytes << "|"
        << static_cast<int>(r.model_state) << "|" << static_cast<int>(r.model_verdict) << "\n";
    out << "runtime=" << r.runtime_resolution.runtime_id << "|"
        << r.runtime_resolution.runtime_version << "|" << r.runtime_resolution.build_id << "|"
        << r.runtime_resolution.snapshot_key << "|"
        << static_cast<int>(r.runtime_resolution.state) << "|"
        << static_cast<int>(r.runtime_resolution.verdict) << "|" << r.runtime_resolution.reasons
        << "\n";
    out << "trust=" << r.trusted << "|" << r.trust_metadata_digest << "|" << r.trust_key_id
        << "\n";
    out << "provider=" << r.provider_id << "|" << r.provider_version << "\n";
    out << "contracts=" << r.input_contract_digest << "|" << r.output_contract_digest << "|"
        << r.model_input_contract_digest << "|" << r.model_output_contract_digest << "\n";
    out << "preprocess=" << r.preprocess_count;
    for (uint32_t i = 0; i < r.preprocess_count && i < EF_PREDICTOR_MAX_OPS; ++i) {
        out << "|" << r.preprocess_ops[i].operation_id << "@"
            << r.preprocess_ops[i].operation_version;
    }
    out << "\npostprocess=" << r.postprocess_count;
    for (uint32_t i = 0; i < r.postprocess_count && i < EF_PREDICTOR_MAX_OPS; ++i) {
        out << "|" << r.postprocess_ops[i].operation_id << "@"
            << r.postprocess_ops[i].operation_version;
    }
    out << "\n";
    return contract::sha256_hex(out.str());
}

ef_status_t validate_resolution_report(const ef_predictor_resolution_t& r,
                                       ef_contract_error_t* error) {
    contract::clear_error(error);
    if (r.struct_size != sizeof(r) || r.struct_version != EF_PREDICTOR_RESOLUTION_VERSION ||
        r.flags != 0) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_RESOLUTION_INVALID, -1, "", "resolution",
                              "resolution struct size/version/flags invalid");
    }
    if (!contract::valid_id(r.predictor_id, EF_CONTRACT_ID_MAX) || r.predictor_version == 0 ||
        r.trusted != 1 || !contract::valid_id(r.model_id, EF_MODEL_ID_MAX) ||
        r.model_version <= 0 || !contract::valid_token(r.variant, EF_MODEL_VARIANT_MAX) ||
        !contract::valid_digest_hex(r.manifest_digest) ||
        !contract::valid_digest_hex(r.artifact_sha256) ||
        !contract::valid_id(r.provider_id, EF_CONTRACT_ID_MAX) || r.provider_version == 0) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_RESOLUTION_INVALID, -1, "", "resolution",
                              "resolution identity/dependency pin is invalid or untrusted");
    }
    if (!contract::valid_digest_hex(r.input_contract_digest) ||
        !contract::valid_digest_hex(r.output_contract_digest) ||
        !contract::valid_digest_hex(r.model_input_contract_digest) ||
        !contract::valid_digest_hex(r.model_output_contract_digest) ||
        !contract::valid_digest_hex(r.resolution_digest)) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_RESOLUTION_INVALID, -1, "", "resolution",
                              "resolution digests are invalid");
    }
    if (r.preprocess_count > EF_PREDICTOR_MAX_OPS ||
        r.postprocess_count > EF_PREDICTOR_MAX_OPS) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_RESOLUTION_INVALID, -1, "", "resolution",
                              "resolution operation count exceeds bound");
    }
    const auto& rt = r.runtime_resolution;
    if (rt.struct_size != sizeof(rt) || rt.struct_version != EF_RUNTIME_RESOLUTION_VERSION ||
        rt.flags != 0 || rt.state != EF_MODEL_STATE_INSTALLED ||
        rt.verdict != EF_MODEL_VERDICT_COMPATIBLE || rt.reasons != 0) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_RESOLUTION_INVALID, -1, "", "runtime",
                              "resolution runtime slice is not a compatible installed pin");
    }
    if (std::strcmp(rt.model_id, r.model_id) != 0 || rt.version != r.model_version ||
        std::strcmp(rt.variant, r.variant) != 0 ||
        std::strcmp(rt.manifest_digest, r.manifest_digest) != 0 ||
        std::strcmp(rt.artifact_sha256, r.artifact_sha256) != 0 ||
        rt.artifact_bytes != r.artifact_bytes ||
        !contract::valid_digest_hex(rt.snapshot_key) ||
        !contract::valid_token(rt.runtime_id, EF_RUNTIME_ID_MAX)) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_RESOLUTION_INVALID, -1, "", "runtime",
                              "resolution runtime slice does not match top-level pins");
    }
    const std::string expected = resolution_digest_hex(r);
    if (expected != r.resolution_digest) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_RESOLUTION_INVALID, -1, "", "resolution",
                              "resolution digest does not match canonical pinned fields");
    }
    return EF_OK;
}

ef_status_t serialize_spec(const ef_predictor_spec_t* spec, char* out_text, size_t capacity,
                           size_t* out_length, ef_contract_error_t* error) {
    if (spec == nullptr || out_text == nullptr || out_length == nullptr) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, -1, "", "spec",
                              "spec serialization arguments invalid");
    }
    ef_status_t status = validate_predictor_spec(*spec, error);
    if (status != EF_OK) return status;
    std::ostringstream out;
    out << "edgeflow.predictor.v1\n";
    out << "predictor_id=" << spec->predictor_id << "\n";
    out << "predictor_version=" << spec->predictor_version << "\n";
    out << "model_id=" << spec->model_id << "\n";
    out << "model_version=" << spec->model_version << "\n";
    out << "variant=" << spec->variant << "\n";
    out << "manifest_digest=" << spec->manifest_digest << "\n";
    out << "provider_id=" << spec->provider_id << "\n";
    out << "provider_version=" << spec->provider_version << "\n";
    out << "required_runtime_id=" << spec->required_runtime_id << "\n";
    out << "required_capability_snapshot_key=" << spec->required_capability_snapshot_key << "\n";
    out << "preprocess_count=" << spec->preprocess_count << "\n";
    for (uint32_t i = 0; i < spec->preprocess_count; ++i) {
        out << "preprocess=" << spec->preprocess_ops[i].operation_id << "|"
            << spec->preprocess_ops[i].operation_version << "\n";
    }
    out << "postprocess_count=" << spec->postprocess_count << "\n";
    for (uint32_t i = 0; i < spec->postprocess_count; ++i) {
        out << "postprocess=" << spec->postprocess_ops[i].operation_id << "|"
            << spec->postprocess_ops[i].operation_version << "\n";
    }
    out << "flags=" << spec->flags << "\n";
    const std::pair<const char*, const ef_contract_t*> contracts[] = {
        {"input_contract", &spec->input_contract},
        {"output_contract", &spec->output_contract},
        {"model_input_contract", &spec->model_input_contract},
        {"model_output_contract", &spec->model_output_contract},
    };
    for (const auto& item : contracts) {
        out << item.first << "_begin\n";
        out << contract::canonical_contract_text(*item.second);
        out << item.first << "_end\n";
    }
    const std::string text = out.str();
    *out_length = text.size();
    if (capacity < text.size() + 1) {
        return contract::fail(error, EF_QUOTA, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, -1, "", "capacity",
                              "predictor spec serialization buffer too small");
    }
    std::memcpy(out_text, text.data(), text.size());
    out_text[text.size()] = '\0';
    return EF_OK;
}

ef_status_t deserialize_spec(const char* text, size_t length, ef_predictor_spec_t* out_spec,
                             ef_contract_error_t* error) {
    if (text == nullptr || out_spec == nullptr || length == 0 ||
        length > EF_CONTRACT_MAX_TEXT_BYTES * 2) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, -1, "", "text",
                              "predictor spec text is missing or oversize");
    }
    std::memset(out_spec, 0, sizeof *out_spec);
    out_spec->struct_size = sizeof *out_spec;
    out_spec->struct_version = EF_PREDICTOR_SPEC_VERSION;
    const std::string body(text, length);
    std::vector<std::string> lines;
    {
        std::string current;
        for (char c : body) {
            if (c == '\n') {
                lines.push_back(current);
                current.clear();
            } else {
                current.push_back(c);
            }
        }
        if (!current.empty()) lines.push_back(current);
    }
    if (lines.empty() || lines[0] != "edgeflow.predictor.v1") {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, -1, "", "header",
                              "missing or unsupported predictor spec header");
    }
    std::map<std::string, std::string> fields;
    unsigned seen_sections = 0;
    size_t index = 1;
    auto require_simple = [&](const char* key, std::string* value) -> bool {
        const std::string prefix = std::string(key) + "=";
        if (index >= lines.size() || lines[index].rfind(prefix, 0) != 0) return false;
        *value = lines[index].substr(prefix.size());
        ++index;
        return true;
    };
    std::string value;
    static const char* ordered_fields[] = {
        "predictor_id", "predictor_version", "model_id", "model_version", "variant",
        "manifest_digest", "provider_id", "provider_version", "required_runtime_id",
        "required_capability_snapshot_key", "preprocess_count"};
    for (const char* key : ordered_fields) {
        if (!require_simple(key, &value)) {
            return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                                  EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, -1, "", key,
                                  "predictor spec field missing or out of order");
        }
        fields[key] = value;
    }
    uint64_t count = 0;
    if (!parse_u64(fields["preprocess_count"], &count) || count > EF_PREDICTOR_MAX_OPS) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, -1, "", "preprocess_count",
                              "preprocess count invalid");
    }
    out_spec->preprocess_count = static_cast<uint32_t>(count);
    for (uint32_t i = 0; i < out_spec->preprocess_count; ++i) {
        if (!require_simple("preprocess", &value)) {
            return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                                  EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, static_cast<int>(i), "",
                                  "preprocess_ops", "preprocess reference missing");
        }
        auto sep = value.find('|');
        if (sep == std::string::npos) {
            return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                                  EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, static_cast<int>(i), "",
                                  "preprocess_ops", "malformed preprocess reference");
        }
        const std::string id = value.substr(0, sep);
        uint64_t version = 0;
        if (!contract::valid_id(id.c_str(), EF_CONTRACT_OP_ID_MAX) ||
            !parse_u64(value.substr(sep + 1), &version)) {
            return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                                  EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, static_cast<int>(i), "",
                                  "preprocess_ops", "malformed preprocess reference");
        }
        copy_token(out_spec->preprocess_ops[i].operation_id,
                   sizeof out_spec->preprocess_ops[i].operation_id, id.c_str());
        out_spec->preprocess_ops[i].operation_version = version;
    }
    if (!require_simple("postprocess_count", &value) ||
        !parse_u64(value, &count) || count > EF_PREDICTOR_MAX_OPS) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, -1, "", "postprocess_count",
                              "postprocess count invalid");
    }
    out_spec->postprocess_count = static_cast<uint32_t>(count);
    for (uint32_t i = 0; i < out_spec->postprocess_count; ++i) {
        if (!require_simple("postprocess", &value)) {
            return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                                  EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, static_cast<int>(i), "",
                                  "postprocess_ops", "postprocess reference missing");
        }
        auto sep = value.find('|');
        if (sep == std::string::npos) {
            return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                                  EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, static_cast<int>(i), "",
                                  "postprocess_ops", "malformed postprocess reference");
        }
        const std::string id = value.substr(0, sep);
        uint64_t version = 0;
        if (!contract::valid_id(id.c_str(), EF_CONTRACT_OP_ID_MAX) ||
            !parse_u64(value.substr(sep + 1), &version)) {
            return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                                  EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, static_cast<int>(i), "",
                                  "postprocess_ops", "malformed postprocess reference");
        }
        copy_token(out_spec->postprocess_ops[i].operation_id,
                   sizeof out_spec->postprocess_ops[i].operation_id, id.c_str());
        out_spec->postprocess_ops[i].operation_version = version;
    }
    if (!require_simple("flags", &value) || !parse_u64(value, &count) || count != 0) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, -1, "", "flags",
                              "spec flags invalid");
    }
    auto read_section = [&](const char* name, ef_contract_t* out_contract) -> ef_status_t {
        const std::string begin = std::string(name) + "_begin";
        const std::string end = std::string(name) + "_end";
        if (index >= lines.size() || lines[index] != begin) {
            return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                                  EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, -1, "", name,
                                  "contract section missing");
        }
        ++index;
        std::string section;
        while (index < lines.size() && lines[index] != end) {
            section += lines[index];
            section += '\n';
            ++index;
        }
        if (index >= lines.size()) {
            return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                                  EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, -1, "", name,
                                  "contract section unterminated");
        }
        ++index;
        ef_contract_error_t contract_error;
        ef_status_t status = contract::deserialize_contract(section.data(), section.size(),
                                                            out_contract, &contract_error);
        if (status != EF_OK) return status;
        ++seen_sections;
        return EF_OK;
    };
    ef_status_t status = read_section("input_contract", &out_spec->input_contract);
    if (status != EF_OK) return status;
    status = read_section("output_contract", &out_spec->output_contract);
    if (status != EF_OK) return status;
    status = read_section("model_input_contract", &out_spec->model_input_contract);
    if (status != EF_OK) return status;
    status = read_section("model_output_contract", &out_spec->model_output_contract);
    if (status != EF_OK) return status;
    for (size_t i = index; i < lines.size(); ++i) {
        if (!lines[i].empty() && lines[i].rfind("opt.", 0) != 0) {
            return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                                  EF_CONTRACT_ERR_UNKNOWN_CRITICAL_FIELD, -1, "", "line",
                                  "unrecognized critical predictor spec line");
        }
    }
    if (seen_sections != 4) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, -1, "", "sections",
                              "missing predictor contract section");
    }
    uint64_t u = 0;
    int64_t i64 = 0;
    if (!contract::valid_id(fields["predictor_id"].c_str(), EF_CONTRACT_ID_MAX) ||
        !parse_u64(fields["predictor_version"], &u)) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, -1, "", "predictor",
                              "predictor id/version invalid");
    }
    copy_token(out_spec->predictor_id, sizeof out_spec->predictor_id,
               fields["predictor_id"].c_str());
    out_spec->predictor_version = u;
    if (!contract::valid_id(fields["model_id"].c_str(), EF_MODEL_ID_MAX) ||
        !parse_i64(fields["model_version"], &i64) ||
        !contract::valid_token(fields["variant"].c_str(), EF_MODEL_VARIANT_MAX) ||
        !contract::valid_digest_hex(fields["manifest_digest"].c_str())) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, -1, "", "model",
                              "model pin fields invalid");
    }
    copy_token(out_spec->model_id, sizeof out_spec->model_id, fields["model_id"].c_str());
    out_spec->model_version = i64;
    copy_token(out_spec->variant, sizeof out_spec->variant, fields["variant"].c_str());
    copy_token(out_spec->manifest_digest, sizeof out_spec->manifest_digest,
               fields["manifest_digest"].c_str());
    if (!contract::valid_id(fields["provider_id"].c_str(), EF_CONTRACT_ID_MAX) ||
        !parse_u64(fields["provider_version"], &u)) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, -1, "", "provider",
                              "provider fields invalid");
    }
    copy_token(out_spec->provider_id, sizeof out_spec->provider_id,
               fields["provider_id"].c_str());
    out_spec->provider_version = u;
    if (fields["required_runtime_id"].size() > EF_RUNTIME_ID_MAX ||
        fields["required_capability_snapshot_key"].size() > EF_MODEL_DIGEST_HEX) {
        return contract::fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_PREDICTOR,
                              EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID, -1, "", "constraints",
                              "runtime constraint field oversize");
    }
    copy_token(out_spec->required_runtime_id, sizeof out_spec->required_runtime_id,
               fields["required_runtime_id"].c_str());
    copy_token(out_spec->required_capability_snapshot_key,
               sizeof out_spec->required_capability_snapshot_key,
               fields["required_capability_snapshot_key"].c_str());
    out_spec->flags = 0;
    status = validate_predictor_spec(*out_spec, error);
    if (status != EF_OK) {
        std::memset(out_spec, 0, sizeof *out_spec);
        out_spec->struct_size = sizeof *out_spec;
        out_spec->struct_version = EF_PREDICTOR_SPEC_VERSION;
        return status;
    }
    return EF_OK;
}

}  // namespace edgeflow::predictor
