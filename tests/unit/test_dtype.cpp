#include "tensor/dtype.h"

#include <string>

int main() {
    struct DtypeCase { ef_dtype_t type; std::size_t bytes; const char* name; };
    const DtypeCase cases[] = {
        {EF_DTYPE_FLOAT32, 4, "float32"},
        {EF_DTYPE_FLOAT16, 2, "float16"},
        {EF_DTYPE_INT8, 1, "int8"},
        {EF_DTYPE_UINT8, 1, "uint8"},
        {EF_DTYPE_INT32, 4, "int32"},
        {EF_DTYPE_INT64, 8, "int64"},
        {EF_DTYPE_BOOL, 1, "bool"},
    };
    for (const auto& item : cases) {
        if (!edgeflow::is_known_dtype(item.type) ||
            edgeflow::dtype_size(item.type) != item.bytes ||
            std::string(edgeflow::dtype_name(item.type)) != item.name) return 1;
    }
    if (edgeflow::is_known_dtype(EF_DTYPE_UNKNOWN) ||
        edgeflow::dtype_size(EF_DTYPE_UNKNOWN) != 0 ||
        std::string(edgeflow::dtype_name(999)) != "unknown") return 2;
    if (!edgeflow::is_runtime_supported_dtype(EF_DTYPE_FLOAT32)) return 3;
    for (const auto& item : cases) {
        if (item.type != EF_DTYPE_FLOAT32 &&
            edgeflow::is_runtime_supported_dtype(item.type)) return 4;
    }
    return 0;
}
