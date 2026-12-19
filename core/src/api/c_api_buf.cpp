#include <edgeflow/edgeflow.h>
#include "api/handle_registry.h"
#include "buffer/buffer.h"
#include "error/error.h"
#include "error/exception_boundary.h"

#include <memory>
#include <utility>

extern "C" EF_API ef_status_t ef_buf_create(const void* data, size_t size, ef_buf_t** out_buf) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_buf == nullptr) return edgeflow::error::set(EF_INVALID_ARGUMENT, "Output buffer pointer is null");
        *out_buf = nullptr;
        if (data == nullptr)  return edgeflow::error::set(EF_INVALID_ARGUMENT, "Buffer source is null");
        if (size == 0)        return edgeflow::error::set(EF_INVALID_ARGUMENT, "Buffer size must be greater than zero");
        auto buffer = edgeflow::Buffer::copy_from(data, size);      // bad_alloc -> EF_OUT_OF_MEMORY
        ef_buf_t* handle = edgeflow::api::register_buffer(std::move(buffer));
        if (handle == nullptr) return edgeflow::error::set(EF_INTERNAL_ERROR, "Buffer registration failed");
        *out_buf = handle;
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_buf_data(
    const ef_buf_t* buf,
    const void** out_data,
    size_t* out_size
) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        // Out-parameters are validated before the handle so a malformed call
        // never writes, and a rejected handle never reaches them either.
        if (out_data == nullptr) return edgeflow::error::set(EF_INVALID_ARGUMENT, "Output data pointer is null");
        if (out_size == nullptr) return edgeflow::error::set(EF_INVALID_ARGUMENT, "Output size pointer is null");
        if (buf == nullptr)      return edgeflow::error::set(EF_INVALID_HANDLE, "Buffer handle is null");

        // The registry treats handles as opaque map keys; the constness of the
        // caller's view does not change what the lookup does.
        auto buffer = edgeflow::api::acquire_buffer(const_cast<ef_buf_t*>(buf));
        if (!buffer) return edgeflow::error::set(EF_INVALID_HANDLE, "Invalid or released buffer handle");

        *out_data = buffer->data();
        *out_size = buffer->size();
        return EF_OK;
    });
}

extern "C" EF_API void ef_buf_release(ef_buf_t* buf) {
    (void)edgeflow::error::boundary([&]() -> ef_status_t {
        if (buf == nullptr) return EF_OK;
        if (!edgeflow::api::release_buffer(buf)) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Invalid or released buffer handle");
        }
        return EF_OK;
    });
}
