#include "dtype.h"

namespace edgeflow {

std::size_t dtype_size(
    ef_dtype_t dtype
) noexcept {
    switch (dtype) {
        case EF_DTYPE_FLOAT32:
        case EF_DTYPE_INT32:
            return 4;

        case EF_DTYPE_FLOAT16:
            return 2;

        case EF_DTYPE_INT8:
        case EF_DTYPE_UINT8:
        case EF_DTYPE_BOOL:
            return 1;

        case EF_DTYPE_INT64:
            return 8;

        default:
            return 0;
    }
}

bool is_known_dtype(
    ef_dtype_t dtype
) noexcept {
    return dtype_size(dtype) != 0;
}

bool is_runtime_supported_dtype(
    ef_dtype_t dtype
) noexcept {
    return dtype == EF_DTYPE_FLOAT32;
}

const char* dtype_name(
    ef_dtype_t dtype
) noexcept {
    switch (dtype) {
        case EF_DTYPE_FLOAT32: return "float32";
        case EF_DTYPE_FLOAT16: return "float16";
        case EF_DTYPE_INT8: return "int8";
        case EF_DTYPE_UINT8: return "uint8";
        case EF_DTYPE_INT32: return "int32";
        case EF_DTYPE_INT64: return "int64";
        case EF_DTYPE_BOOL: return "bool";
        default: return "unknown";
    }
}

}
