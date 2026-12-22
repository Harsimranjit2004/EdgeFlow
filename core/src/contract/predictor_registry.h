#pragma once

#include <edgeflow/ef_contract.h>

#include "contract/contract_engine.h"
#include "model/model_registry.h"

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace edgeflow::predictor {

struct ResolutionPrecheck {
    ef_predictor_spec_t spec{};
    ef_input_provider_info_t provider{};
    std::string input_contract_digest;
    std::string output_contract_digest;
    std::string model_input_contract_digest;
    std::string model_output_contract_digest;
    std::string model_manifest_digest;
    std::string artifact_sha256;
    uint64_t artifact_bytes = 0;
    ef_model_state_t model_state = EF_MODEL_STATE_REGISTERED;
    std::string trust_metadata_digest;
    std::string trust_key_id;
};

class PredictorRegistry {
public:
    ef_status_t register_provider(const ef_input_provider_info_t& provider, ef_contract_error_t* error);
    ef_status_t register_spec(const ef_predictor_spec_t& spec, ef_contract_error_t* error);
    ef_status_t lookup(const std::string& id, uint64_t version, ef_predictor_spec_t* out_spec,
                       ef_contract_error_t* error) const;
    bool lookup_provider(const std::string& id, uint64_t version,
                         ef_input_provider_info_t* out_provider) const;
    std::vector<ef_predictor_info_t> list() const;

private:
    mutable std::mutex mutex_;
    std::map<std::pair<std::string, uint64_t>, ef_input_provider_info_t> providers_;
    std::map<std::pair<std::string, uint64_t>, ef_predictor_spec_t> specs_;
};

ef_status_t validate_provider(const ef_input_provider_info_t& provider, ef_contract_error_t* error);
ef_status_t validate_predictor_spec(const ef_predictor_spec_t& spec, ef_contract_error_t* error);

ef_status_t precheck_resolution(const PredictorRegistry& registry, const std::string& id,
                                uint64_t version, const std::shared_ptr<model::ModelRegistry>& models,
                                const ef_runtime_capabilities_t* capabilities,
                                const ef_trust_verdict_report_t* trust_verdict,
                                ResolutionPrecheck* out, ef_contract_error_t* error);

std::string resolution_digest_hex(const ef_predictor_resolution_t& resolution);
ef_status_t validate_resolution_report(const ef_predictor_resolution_t& resolution,
                                       ef_contract_error_t* error);

ef_status_t serialize_spec(const ef_predictor_spec_t* spec, char* out_text, size_t capacity,
                           size_t* out_length, ef_contract_error_t* error);
ef_status_t deserialize_spec(const char* text, size_t length, ef_predictor_spec_t* out_spec,
                             ef_contract_error_t* error);

}  // namespace edgeflow::predictor
