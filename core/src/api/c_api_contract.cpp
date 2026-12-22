#include <edgeflow/edgeflow.h>

#include "api/handle_registry.h"
#include "contract/contract_engine.h"
#include "error/error.h"
#include "error/exception_boundary.h"

#include <cstring>
#include <memory>
#include <utility>

namespace {

using namespace edgeflow::contract;

ef_status_t finish_error(ef_status_t status, const ef_contract_error_t& error) {
    if (status != EF_OK) {
        edgeflow::error::set(status, error.message[0] != '\0' ? error.message : "contract operation failed");
    }
    return status;
}

ef_contract_error_t run_error(ef_contract_error_t* out_error, const ef_contract_error_t& error) {
    if (out_error != nullptr) *out_error = error;
    return error;
}

}  // namespace

extern "C" EF_API ef_status_t ef_contract_validate(const ef_contract_t* contract,
                                                   ef_contract_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_contract_error_t error;
        clear_error(&error);
        const ef_status_t status = validate_contract(contract, &error);
        if (out_error != nullptr) *out_error = error;
        return finish_error(status, error);
    });
}

extern "C" EF_API ef_status_t ef_contract_digest(
    const ef_contract_t* contract, char out_digest[EF_CONTRACT_DIGEST_HEX + 1],
    ef_contract_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_contract_error_t error;
        clear_error(&error);
        if (out_digest == nullptr) {
            fail(&error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                 EF_CONTRACT_ERR_INVALID_STRUCT, -1, "", "digest", "digest output is null");
            if (out_error != nullptr) *out_error = error;
            return finish_error(EF_INVALID_ARGUMENT, error);
        }
        ef_status_t status = validate_contract(contract, &error);
        if (status == EF_OK) {
            const std::string digest = contract_digest_hex(*contract);
            std::memcpy(out_digest, digest.c_str(), digest.size() + 1);
        }
        if (out_error != nullptr) *out_error = error;
        return finish_error(status, error);
    });
}

extern "C" EF_API ef_status_t ef_contract_serialize(const ef_contract_t* contract,
                                                    char* out_text, size_t capacity,
                                                    size_t* out_length,
                                                    ef_contract_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_contract_error_t error;
        clear_error(&error);
        const ef_status_t status =
            serialize_contract(contract, out_text, capacity, out_length, &error);
        if (out_error != nullptr) *out_error = error;
        return finish_error(status, error);
    });
}

extern "C" EF_API ef_status_t ef_contract_deserialize(const char* text, size_t length,
                                                      ef_contract_t* out_contract,
                                                      ef_contract_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_contract_error_t error;
        clear_error(&error);
        const ef_status_t status = deserialize_contract(text, length, out_contract, &error);
        if (out_error != nullptr) *out_error = error;
        return finish_error(status, error);
    });
}

extern "C" EF_API ef_status_t ef_contract_validate_runtime(
    const ef_contract_t* contract, const ef_runtime_capabilities_t* capabilities,
    ef_contract_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_contract_error_t error;
        clear_error(&error);
        const ef_status_t status = validate_contract_runtime(contract, capabilities, &error);
        if (out_error != nullptr) *out_error = error;
        return finish_error(status, error);
    });
}

extern "C" EF_API ef_status_t ef_contract_validate_values(
    const ef_contract_t* contract, const ef_contract_bound_value_t* values,
    uint32_t value_count, ef_contract_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_contract_error_t error;
        clear_error(&error);
        const ef_status_t status =
            validate_contract_values(contract, values, value_count, false, &error);
        if (out_error != nullptr) *out_error = error;
        return finish_error(status, error);
    });
}

extern "C" EF_API ef_status_t ef_contract_validate_outputs(
    const ef_contract_t* contract, const ef_contract_bound_value_t* outputs,
    uint32_t output_count, ef_contract_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_contract_error_t error;
        clear_error(&error);
        const ef_status_t status =
            validate_contract_values(contract, outputs, output_count, true, &error);
        if (out_error != nullptr) *out_error = error;
        return finish_error(status, error);
    });
}

extern "C" EF_API ef_status_t ef_operation_list(ef_operation_info_t* out_infos,
                                                uint32_t capacity, uint32_t* out_count) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        const ef_status_t status = list_operations(out_infos, capacity, out_count);
        if (status != EF_OK) edgeflow::error::set(status, "operation list failed");
        return status;
    });
}

extern "C" EF_API ef_status_t ef_operation_describe(const char* operation_id,
                                                    uint64_t operation_version,
                                                    ef_operation_desc_t* out_desc,
                                                    ef_contract_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_contract_error_t error;
        clear_error(&error);
        const ef_status_t status =
            describe_operation(operation_id, operation_version, out_desc, &error);
        if (out_error != nullptr) *out_error = error;
        return finish_error(status, error);
    });
}

extern "C" EF_API ef_status_t ef_operation_execute(
    const char* operation_id, uint64_t operation_version,
    const ef_contract_bound_value_t* inputs, uint32_t input_count,
    const ef_contract_t* required_output_contract, ef_operation_output_t* out_output,
    ef_contract_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_contract_error_t error;
        clear_error(&error);
        if (out_output == nullptr) {
            fail(&error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_OPERATION,
                 EF_CONTRACT_ERR_OPERATION_SIGNATURE, -1, "", "output",
                 "operation output pointer is null");
            if (out_error != nullptr) *out_error = error;
            return finish_error(EF_INVALID_ARGUMENT, error);
        }
        std::memset(out_output, 0, sizeof *out_output);
        out_output->struct_size = sizeof *out_output;
        out_output->struct_version = EF_OPERATION_OUTPUT_VERSION;
        OperationOutput output;
        ef_status_t status = execute_operation(operation_id, operation_version, inputs,
                                               input_count, required_output_contract, &output,
                                               &error);
        if (status == EF_OK) {
            out_output->buffer = edgeflow::api::register_buffer(std::move(output.buffer));
            out_output->dtype = output.meta.dtype;
            out_output->rank = output.meta.rank;
            for (uint32_t i = 0; i < EF_MAX_TENSOR_RANK; ++i) {
                out_output->dims[i] = output.meta.dims[i];
            }
            out_output->layout = output.meta.layout;
            out_output->byte_length = output.meta.byte_length;
            out_output->copies = output.meta.copies;
            out_output->bytes_allocated = output.meta.bytes_allocated;
            out_output->estimated_bytes = output.meta.estimated_bytes;
            out_output->flags = 0;
        }
        if (out_error != nullptr) *out_error = error;
        return finish_error(status, error);
    });
}
