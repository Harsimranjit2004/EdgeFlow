#include "adapter/executorch/executorch_error.h"

namespace edgeflow::adapter::executorch {

using ::executorch::runtime::Error;

ef_status_t map_et_error(Error error) noexcept {
    switch (error) {
        case Error::Ok:
            return EF_OK;

        case Error::InvalidArgument:
        case Error::InvalidType:
        case Error::InvalidState:
            return EF_INVALID_ARGUMENT;

        case Error::MemoryAllocationFailed:
        case Error::OutOfResources:
        case Error::DelegateMemoryAllocationFailed:
            return EF_OUT_OF_MEMORY;

        case Error::NotFound:
        case Error::AccessFailed:
            return EF_NOT_FOUND;

        case Error::NotSupported:
        case Error::NotImplemented:
        case Error::OperatorMissing:
        case Error::DelegateInvalidCompatibility:
            return EF_NOT_SUPPORTED;

        default:
            // InvalidProgram, InvalidExternalData, Internal and any future
            // enumerator: a stable runtime failure with the detail kept private.
            return EF_RUNTIME_ERROR;
    }
}

}  // namespace edgeflow::adapter::executorch
