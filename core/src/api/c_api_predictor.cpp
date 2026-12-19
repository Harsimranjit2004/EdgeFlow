#include <edgeflow/edgeflow.h>

#include "api/handle_registry.h"
#include "buffer/buffer.h"
#include "error/error.h"
#include "error/exception_boundary.h"
#include "predictor/predictor.h"
#include "tensor/tensor_spec.h"
#include "tensor/tensor_validation.h"

#include <cstdint>
#include <memory>
#include <utility>

namespace {

// Copies an internal TensorSpec into a caller-provided public descriptor. The
// caller owns struct_size/struct_version; everything else is written here.
// `data` is null and `data_size` carries the required byte count, so a caller
// can size an input buffer without ever seeing an internal pointer.
ef_status_t fill_spec(
    const edgeflow::TensorSpec& spec,
    ef_tensor_desc_t* out_desc
) {
    if (out_desc == nullptr) {
        return edgeflow::error::set(
            EF_INVALID_ARGUMENT, "Output descriptor pointer is null");
    }
    if (out_desc->struct_size < sizeof(ef_tensor_desc_t)) {
        return edgeflow::error::set(
            EF_INVALID_ARGUMENT, "Tensor descriptor structure is too small");
    }
    if (out_desc->struct_version != EF_TENSOR_DESC_VERSION) {
        return edgeflow::error::set(
            EF_NOT_SUPPORTED, "Unsupported tensor descriptor version");
    }

    out_desc->dtype = spec.dtype;
    out_desc->rank = spec.rank;
    for (std::uint32_t index = 0; index < EF_MAX_TENSOR_RANK; ++index) {
        out_desc->shape[index] = 0;
    }
    for (std::uint32_t index = 0; index < spec.rank && index < EF_MAX_TENSOR_RANK; ++index) {
        out_desc->shape[index] = spec.shape[index];
    }
    out_desc->flags = 0;
    out_desc->data = nullptr;
    out_desc->data_size = spec.byte_count;
    return EF_OK;
}

}  // namespace

extern "C" EF_API ef_status_t ef_predictor_create(
    ef_engine_t* engine,
    const char* model_name,
    ef_predictor_t** out_predictor
) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_predictor == nullptr) {
            return edgeflow::error::set(
                EF_INVALID_ARGUMENT, "Output predictor pointer is null");
        }
        *out_predictor = nullptr;

        if (model_name == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "Model name is null");
        }
        if (model_name[0] == '\0') {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "Model name is empty");
        }
        if (engine == nullptr) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Engine handle is null");
        }

        auto engine_ref = edgeflow::api::acquire_engine(engine);
        if (!engine_ref) {
            return edgeflow::error::set(
                EF_INVALID_HANDLE, "Invalid or released engine handle");
        }

        auto execution = engine_ref->create_executor(model_name);
        if (!execution) {
            return edgeflow::error::set(
                EF_NOT_FOUND,
                "No executor is registered for the requested model");
        }

        auto predictor = std::make_shared<edgeflow::Predictor>(
            std::move(engine_ref), std::move(execution));
        ef_predictor_t* handle =
            edgeflow::api::register_predictor(std::move(predictor));
        if (handle == nullptr) {
            return edgeflow::error::set(
                EF_INTERNAL_ERROR, "Predictor registration failed");
        }

        *out_predictor = handle;
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_predictor_warm(ef_predictor_t* predictor) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (predictor == nullptr) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Predictor handle is null");
        }
        auto object = edgeflow::api::acquire_predictor(predictor);
        if (!object) {
            return edgeflow::error::set(
                EF_INVALID_HANDLE, "Invalid or released predictor handle");
        }
        return object->warm();
    });
}

extern "C" EF_API ef_status_t ef_predictor_input_spec(
    const ef_predictor_t* predictor,
    ef_tensor_desc_t* out_desc
) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_desc == nullptr) {
            return edgeflow::error::set(
                EF_INVALID_ARGUMENT, "Output descriptor pointer is null");
        }
        // The registry treats handles as opaque keys; constness of the caller's
        // view does not change the lookup.
        auto object = edgeflow::api::acquire_predictor(
            const_cast<ef_predictor_t*>(predictor));
        if (!object) {
            return edgeflow::error::set(
                EF_INVALID_HANDLE, "Invalid or released predictor handle");
        }
        return fill_spec(object->input_spec(), out_desc);
    });
}

extern "C" EF_API ef_status_t ef_predictor_output_spec(
    const ef_predictor_t* predictor,
    ef_tensor_desc_t* out_desc
) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_desc == nullptr) {
            return edgeflow::error::set(
                EF_INVALID_ARGUMENT, "Output descriptor pointer is null");
        }
        auto object = edgeflow::api::acquire_predictor(
            const_cast<ef_predictor_t*>(predictor));
        if (!object) {
            return edgeflow::error::set(
                EF_INVALID_HANDLE, "Invalid or released predictor handle");
        }
        return fill_spec(object->output_spec(), out_desc);
    });
}

extern "C" EF_API ef_status_t ef_predictor_predict(
    ef_predictor_t* predictor,
    const ef_tensor_desc_t* input,
    ef_buf_t** out_buf
) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_buf == nullptr) {
            return edgeflow::error::set(
                EF_INVALID_ARGUMENT, "Output buffer pointer is null");
        }
        *out_buf = nullptr;

        if (input == nullptr) {
            return edgeflow::error::set(
                EF_INVALID_ARGUMENT, "Input tensor descriptor is null");
        }
        if (predictor == nullptr) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Predictor handle is null");
        }

        auto object = edgeflow::api::acquire_predictor(predictor);
        if (!object) {
            return edgeflow::error::set(
                EF_INVALID_HANDLE, "Invalid or released predictor handle");
        }

        // Metadata is validated by the shared validator, never re-implemented
        // here; the comparison against the contract is exact, fixed-shape only.
        edgeflow::TensorSpec parsed;
        const ef_status_t validation = edgeflow::validate_tensor_desc(input, parsed);
        if (validation != EF_OK) return validation;

        if (!edgeflow::tensor_specs_match(object->input_spec(), parsed)) {
            return edgeflow::error::set(
                EF_INVALID_ARGUMENT,
                "Input tensor does not match the predictor input contract");
        }

        // Borrowed in, owned for the call: the caller's bytes never outlive this
        // function, and the executor gets storage it can rely on.
        auto input_copy = edgeflow::Buffer::copy_from(input->data, parsed.byte_count);

        std::shared_ptr<edgeflow::Buffer> output;
        const ef_status_t predicted = object->predict(*input_copy, output);
        if (predicted != EF_OK) return predicted;
        if (!output) {
            return edgeflow::error::set(
                EF_RUNTIME_ERROR, "Predictor produced no output");
        }

        ef_buf_t* handle = edgeflow::api::register_buffer(std::move(output));
        if (handle == nullptr) {
            return edgeflow::error::set(
                EF_INTERNAL_ERROR, "Output buffer registration failed");
        }

        *out_buf = handle;
        return EF_OK;
    });
}

extern "C" EF_API void ef_predictor_destroy(ef_predictor_t* predictor) {
    (void)edgeflow::error::boundary([&]() -> ef_status_t {
        if (predictor == nullptr) return EF_OK;
        if (!edgeflow::api::release_predictor(predictor)) {
            return edgeflow::error::set(
                EF_INVALID_HANDLE, "Invalid or released predictor handle");
        }
        return EF_OK;
    });
}
