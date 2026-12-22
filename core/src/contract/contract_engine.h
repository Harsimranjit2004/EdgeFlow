#pragma once

#include <edgeflow/ef_contract.h>
#include <edgeflow/ef_model.h>
#include <edgeflow/ef_runtime.h>

#include "buffer/buffer.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace edgeflow::contract {

void clear_error(ef_contract_error_t* error);
ef_status_t fail(ef_contract_error_t* error, ef_status_t status, uint32_t layer, uint32_t code,
                 int port_index, const char* port_name, const char* field, const char* message);

bool valid_token(const char* text, size_t max_len);
bool valid_id(const char* text, size_t max_len);
bool valid_port_name(const char* text);
bool valid_digest_hex(const char* text);

ef_status_t validate_contract(const ef_contract_t* contract, ef_contract_error_t* error);
ef_status_t validate_contract_runtime(const ef_contract_t* contract,
                                      const ef_runtime_capabilities_t* capabilities,
                                      ef_contract_error_t* error);
ef_status_t validate_contract_values(const ef_contract_t* contract,
                                     const ef_contract_bound_value_t* values,
                                     uint32_t value_count, bool outputs,
                                     ef_contract_error_t* error);
ef_status_t serialize_contract(const ef_contract_t* contract, char* out_text, size_t capacity,
                               size_t* out_length, ef_contract_error_t* error);
ef_status_t deserialize_contract(const char* text, size_t length, ef_contract_t* out_contract,
                                 ef_contract_error_t* error);
std::string canonical_contract_text(const ef_contract_t& contract);
std::string contract_digest_hex(const ef_contract_t& contract);
std::string sha256_hex(const std::string& bytes);

bool tensors_semantically_equal(const ef_contract_tensor_t& a, const ef_contract_tensor_t& b);
bool tensor_lists_equal(const ef_contract_tensor_t* a, uint32_t a_count,
                        const ef_contract_tensor_t* b, uint32_t b_count);
bool tensor_lists_chain_compatible(const ef_contract_tensor_t* provided, uint32_t provided_count,
                                   const ef_contract_tensor_t* required, uint32_t required_count);
bool tensor_matches_manifest_input(const ef_contract_tensor_t& tensor,
                                   const uint32_t manifest_dtype, uint32_t manifest_rank,
                                   const uint32_t* manifest_dims);

struct OperationOutputMeta {
    ef_dtype_t dtype = EF_DTYPE_UNKNOWN;
    uint32_t rank = 0;
    int64_t dims[EF_MAX_TENSOR_RANK] = {};
    uint32_t layout = EF_CONTRACT_LAYOUT_UNSPECIFIED;
    uint64_t byte_length = 0;
    uint32_t copies = 0;
    uint64_t bytes_allocated = 0;
    uint64_t estimated_bytes = 0;
};

struct OperationOutput {
    std::shared_ptr<Buffer> buffer;
    OperationOutputMeta meta;
};

using OperationImpl = std::function<ef_status_t(const std::vector<const ef_contract_bound_value_t*>& inputs,
                                                std::vector<uint8_t>* out_bytes,
                                                OperationOutputMeta* out_meta,
                                                std::string* error)>;

ef_status_t list_operations(ef_operation_info_t* out_infos, uint32_t capacity, uint32_t* out_count);
ef_status_t describe_operation(const char* operation_id, uint64_t operation_version,
                               ef_operation_desc_t* out_desc, ef_contract_error_t* error);
ef_status_t execute_operation(const char* operation_id, uint64_t operation_version,
                              const ef_contract_bound_value_t* inputs, uint32_t input_count,
                              const ef_contract_t* required_output_contract,
                              OperationOutput* out_output, ef_contract_error_t* error);

struct CustomOperationInput {
    std::string operation_id;
    uint64_t operation_version = 0;
    ef_contract_t input_contract{};
    ef_contract_t output_contract{};
    uint32_t declared_copies = 0;
    uint32_t declared_allocations = 1;
    uint64_t max_resource_estimate_bytes = 0;
    bool allowlisted = false;
    OperationImpl impl;
};

// Internal test/extension seam: validates the operation schema and stores it,
// but `allowlisted=false` entries are never selectable by execute/resolution.
ef_status_t register_custom_operation(const CustomOperationInput& input, std::string* error);

// Test-only cleanup of internal custom operations (ids starting with "test.").
void clear_custom_operations_for_test();

}  // namespace edgeflow::contract
