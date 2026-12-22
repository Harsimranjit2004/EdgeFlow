#include <edgeflow/edgeflow.h>

#include "api/handle_registry.h"
#include "api/model_handles.h"
#include "buffer/buffer.h"
#include "error/error.h"
#include "error/exception_boundary.h"
#include "session/session_manager.h"
#include "session/session_tokens.h"
#include "tensor/tensor_spec.h"
#include "tensor/tensor_validation.h"

#include <cstring>
#include <memory>
#include <string>
#include <utility>

namespace {

ef_status_t return_status(ef_status_t status, const std::string& error) {
    if (status != EF_OK) {
        edgeflow::error::set(status, error.empty() ? "session operation failed" : error.c_str());
    }
    return status;
}

ef_status_t fill_spec(const edgeflow::TensorSpec& spec, ef_tensor_desc_t* out_desc) {
    if (out_desc == nullptr) {
        return edgeflow::error::set(EF_INVALID_ARGUMENT, "Output descriptor pointer is null");
    }
    if (out_desc->struct_size < sizeof(ef_tensor_desc_t)) {
        return edgeflow::error::set(EF_INVALID_ARGUMENT, "Tensor descriptor structure is too small");
    }
    if (out_desc->struct_version != EF_TENSOR_DESC_VERSION) {
        return edgeflow::error::set(EF_NOT_SUPPORTED, "Unsupported tensor descriptor version");
    }
    out_desc->dtype = spec.dtype;
    out_desc->rank = spec.rank;
    for (uint32_t i = 0; i < EF_MAX_TENSOR_RANK; ++i) out_desc->shape[i] = 0;
    for (uint32_t i = 0; i < spec.rank && i < EF_MAX_TENSOR_RANK; ++i) {
        out_desc->shape[i] = spec.shape[i];
    }
    out_desc->flags = 0;
    out_desc->data = nullptr;
    out_desc->data_size = spec.byte_count;
    return EF_OK;
}

bool valid_reason(const char* reason) {
    if (reason == nullptr) return true;
    const std::size_t length = std::strlen(reason);
    if (length > EF_SESSION_REASON_MAX) return false;
    for (std::size_t i = 0; i < length; ++i) {
        const unsigned char c = static_cast<unsigned char>(reason[i]);
        if (c < 0x20 || c >= 0x7f) return false;
    }
    return true;
}

}  // namespace

extern "C" EF_API ef_status_t ef_session_manager_create(
    const ef_session_manager_config_t* config,
    ef_session_manager_t** out_manager) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_manager == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "Manager output pointer is null");
        }
        *out_manager = nullptr;
        if (config == nullptr || config->struct_size < sizeof(ef_session_manager_config_t)) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "Session manager config is invalid");
        }
        auto registry = edgeflow::api::acquire_model_registry(config->registry);
        if (!registry) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Invalid model registry handle");
        }
        std::shared_ptr<edgeflow::session::SessionManager> manager;
        std::string error;
        const ef_status_t status =
            edgeflow::session::SessionManager::create(*config, std::move(registry), &manager, &error);
        if (status != EF_OK) return return_status(status, error);
        ef_session_manager_t* handle = edgeflow::session::register_manager(std::move(manager));
        if (handle == nullptr) {
            return edgeflow::error::set(EF_INTERNAL_ERROR, "Session manager registration failed");
        }
        *out_manager = handle;
        return EF_OK;
    });
}

extern "C" EF_API void ef_session_manager_destroy(ef_session_manager_t* manager) {
    (void)edgeflow::error::boundary([&]() -> ef_status_t {
        if (manager == nullptr) return EF_OK;
        auto object = edgeflow::session::take_manager(manager);
        if (!object) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Invalid session manager handle");
        }
        std::string ignored;
        (void)object->shutdown(&ignored);
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_session_manager_shutdown(ef_session_manager_t* manager) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (manager == nullptr) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Session manager handle is null");
        }
        auto object = edgeflow::session::acquire_manager(manager);
        if (!object) {
            return edgeflow::error::set(EF_INVALID_HANDLE,
                                        "Invalid or released session manager handle");
        }
        std::string error;
        const ef_status_t status = object->shutdown(&error);
        return return_status(status, error);
    });
}

extern "C" EF_API ef_status_t ef_session_manager_apply_memory_pressure(
    ef_session_manager_t* manager,
    uint32_t percent_reduction) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (manager == nullptr) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Session manager handle is null");
        }
        auto object = edgeflow::session::acquire_manager(manager);
        if (!object) {
            return edgeflow::error::set(EF_INVALID_HANDLE,
                                        "Invalid or released session manager handle");
        }
        std::string error;
        const ef_status_t status = object->apply_memory_pressure(percent_reduction, &error);
        return return_status(status, error);
    });
}

extern "C" EF_API ef_status_t ef_session_manager_get_stats(
    const ef_session_manager_t* manager,
    ef_session_manager_stats_t* out_stats) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_stats == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "Stats output pointer is null");
        }
        if (manager == nullptr) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Session manager handle is null");
        }
        auto object = edgeflow::session::acquire_manager(const_cast<ef_session_manager_t*>(manager));
        if (!object) {
            return edgeflow::error::set(EF_INVALID_HANDLE,
                                        "Invalid or released session manager handle");
        }
        std::string error;
        const ef_status_t status = object->stats(out_stats, &error);
        return return_status(status, error);
    });
}

extern "C" EF_API ef_status_t ef_session_open(
    ef_session_manager_t* manager,
    const ef_runtime_resolution_t* resolution,
    const ef_session_open_options_t* options,
    ef_session_t** out_session) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_session == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "Session output pointer is null");
        }
        *out_session = nullptr;
        if (manager == nullptr) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Session manager handle is null");
        }
        if (resolution == nullptr || options == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT,
                                        "Resolution or open options pointer is null");
        }
        auto object = edgeflow::session::acquire_manager(manager);
        if (!object) {
            return edgeflow::error::set(EF_INVALID_HANDLE,
                                        "Invalid or released session manager handle");
        }
        std::shared_ptr<edgeflow::session::Session> session;
        std::string error;
        const ef_status_t status = object->open(*resolution, *options, &session, &error);
        if (status != EF_OK) return return_status(status, error);
        ef_session_t* handle = edgeflow::session::register_session(std::move(session));
        if (handle == nullptr) {
            return edgeflow::error::set(EF_INTERNAL_ERROR, "Session registration failed");
        }
        *out_session = handle;
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_session_release(ef_session_t* session) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (session == nullptr) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Session handle is null");
        }
        if (!edgeflow::session::release_session(session)) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Invalid or released session handle");
        }
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_session_get_info(
    const ef_session_t* session,
    ef_session_info_t* out_info) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_info == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "Info output pointer is null");
        }
        if (session == nullptr) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Session handle is null");
        }
        auto object = edgeflow::session::acquire_session(const_cast<ef_session_t*>(session));
        if (!object) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Invalid or released session handle");
        }
        std::string error;
        const ef_status_t status = object->get_info(out_info, &error);
        return return_status(status, error);
    });
}

extern "C" EF_API ef_status_t ef_session_input_spec(
    const ef_session_t* session,
    ef_tensor_desc_t* out_desc) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_desc == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "Output descriptor pointer is null");
        }
        if (session == nullptr) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Session handle is null");
        }
        auto object = edgeflow::session::acquire_session(const_cast<ef_session_t*>(session));
        if (!object) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Invalid or released session handle");
        }
        edgeflow::TensorSpec spec;
        std::string error;
        const ef_status_t status = object->input_spec(&spec, &error);
        if (status != EF_OK) return return_status(status, error);
        return fill_spec(spec, out_desc);
    });
}

extern "C" EF_API ef_status_t ef_session_output_spec(
    const ef_session_t* session,
    ef_tensor_desc_t* out_desc) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_desc == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "Output descriptor pointer is null");
        }
        if (session == nullptr) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Session handle is null");
        }
        auto object = edgeflow::session::acquire_session(const_cast<ef_session_t*>(session));
        if (!object) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Invalid or released session handle");
        }
        edgeflow::TensorSpec spec;
        std::string error;
        const ef_status_t status = object->output_spec(&spec, &error);
        if (status != EF_OK) return return_status(status, error);
        return fill_spec(spec, out_desc);
    });
}

extern "C" EF_API ef_status_t ef_session_close(ef_session_t* session) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (session == nullptr) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Session handle is null");
        }
        auto object = edgeflow::session::acquire_session(session);
        if (!object) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Invalid or released session handle");
        }
        std::string error;
        const ef_status_t status = object->request_close(&error);
        return return_status(status, error);
    });
}

extern "C" EF_API ef_status_t ef_session_quarantine(ef_session_t* session, const char* reason) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (session == nullptr) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Session handle is null");
        }
        if (!valid_reason(reason)) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "Quarantine reason is invalid");
        }
        auto object = edgeflow::session::acquire_session(session);
        if (!object) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Invalid or released session handle");
        }
        std::string error;
        const ef_status_t status = object->quarantine(reason, &error);
        return return_status(status, error);
    });
}

extern "C" EF_API ef_status_t ef_session_lease_acquire(
    ef_session_t* session,
    ef_session_lease_t** out_lease) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_lease == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "Lease output pointer is null");
        }
        *out_lease = nullptr;
        if (session == nullptr) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Session handle is null");
        }
        auto object = edgeflow::session::acquire_session(session);
        if (!object) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Invalid or released session handle");
        }
        std::shared_ptr<edgeflow::session::LeaseRecord> lease;
        std::string error;
        const ef_status_t status = object->acquire_lease(&lease, &error);
        if (status != EF_OK) return return_status(status, error);
        ef_session_lease_t* handle = edgeflow::session::register_lease(std::move(lease));
        if (handle == nullptr) {
            return edgeflow::error::set(EF_INTERNAL_ERROR, "Lease registration failed");
        }
        *out_lease = handle;
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_session_lease_release(ef_session_lease_t* lease) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (lease == nullptr) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Lease handle is null");
        }
        auto record = edgeflow::session::take_lease(lease);
        if (!record) {
            return edgeflow::error::set(EF_INVALID_HANDLE,
                                        "Invalid, stale or already released lease handle");
        }
        std::string error;
        const ef_status_t status = record->session->release_lease(*record, &error);
        return return_status(status, error);
    });
}

static ef_status_t execute_lease_impl(
    std::shared_ptr<edgeflow::session::LeaseRecord> record,
    const ef_tensor_desc_t* input,
    ef_buf_t** out_buf) {
    if (out_buf == nullptr) {
        return edgeflow::error::set(EF_INVALID_ARGUMENT, "Output buffer pointer is null");
    }
    *out_buf = nullptr;
    if (input == nullptr) {
        return edgeflow::error::set(EF_INVALID_ARGUMENT, "Input tensor descriptor is null");
    }
    edgeflow::TensorSpec parsed;
    const ef_status_t validation = edgeflow::validate_tensor_desc(input, parsed);
    if (validation != EF_OK) return validation;
    auto input_copy = edgeflow::Buffer::copy_from(input->data, parsed.byte_count);
    std::shared_ptr<edgeflow::Buffer> output;
    std::string error;
    const ef_status_t status =
        record->session->execute_with_lease(*record, parsed, *input_copy, &output, &error);
    if (status != EF_OK) return return_status(status, error);
    if (!output) {
        return edgeflow::error::set(EF_RUNTIME_ERROR, "Session produced no output");
    }
    ef_buf_t* handle = edgeflow::api::register_buffer(std::move(output));
    if (handle == nullptr) {
        return edgeflow::error::set(EF_INTERNAL_ERROR, "Output buffer registration failed");
    }
    *out_buf = handle;
    return EF_OK;
}

extern "C" EF_API ef_status_t ef_session_lease_execute(
    ef_session_lease_t* lease,
    const ef_tensor_desc_t* input,
    ef_buf_t** out_buf) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (lease == nullptr) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Lease handle is null");
        }
        auto record = edgeflow::session::acquire_lease(lease);
        if (!record) {
            return edgeflow::error::set(EF_INVALID_HANDLE,
                                        "Invalid, stale or already released lease handle");
        }
        return execute_lease_impl(std::move(record), input, out_buf);
    });
}

extern "C" EF_API ef_status_t ef_session_execute(
    ef_session_t* session,
    const ef_tensor_desc_t* input,
    ef_buf_t** out_buf) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_buf == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "Output buffer pointer is null");
        }
        *out_buf = nullptr;
        if (input == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "Input tensor descriptor is null");
        }
        if (session == nullptr) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Session handle is null");
        }
        auto object = edgeflow::session::acquire_session(session);
        if (!object) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Invalid or released session handle");
        }
        edgeflow::TensorSpec parsed;
        const ef_status_t validation = edgeflow::validate_tensor_desc(input, parsed);
        if (validation != EF_OK) return validation;
        auto input_copy = edgeflow::Buffer::copy_from(input->data, parsed.byte_count);
        std::shared_ptr<edgeflow::Buffer> output;
        std::string error;
        const ef_status_t status = object->execute(parsed, *input_copy, &output, &error);
        if (status != EF_OK) return return_status(status, error);
        if (!output) {
            return edgeflow::error::set(EF_RUNTIME_ERROR, "Session produced no output");
        }
        ef_buf_t* handle = edgeflow::api::register_buffer(std::move(output));
        if (handle == nullptr) {
            return edgeflow::error::set(EF_INTERNAL_ERROR, "Output buffer registration failed");
        }
        *out_buf = handle;
        return EF_OK;
    });
}
