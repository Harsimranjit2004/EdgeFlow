#include "tensor/tensor_validation.h"
#include "tensor/dtype.h"
#include "error/error.h"

#include <cstddef>
#include <cstdint>
#include <limits>

namespace {

ef_tensor_desc_t valid_desc(
    ef_dtype_t dtype = EF_DTYPE_FLOAT32,
    std::uint32_t rank = 2,
    void* data = nullptr
) {
    ef_tensor_desc_t descriptor{};
    descriptor.struct_size = sizeof(descriptor);
    descriptor.struct_version = EF_TENSOR_DESC_VERSION;
    descriptor.dtype = dtype;
    descriptor.rank = rank;
    descriptor.shape[0] = 1;
    descriptor.shape[1] = 10;
    descriptor.data = data;
    descriptor.data_size = 40;
    return descriptor;
}

edgeflow::TensorSpec sentinel_spec() {
    edgeflow::TensorSpec spec;
    spec.dtype = EF_DTYPE_INT8;
    spec.rank = 3;
    spec.shape[0] = 71;
    spec.strides[0] = 73;
    spec.element_count = 79;
    spec.byte_count = 83;
    return spec;
}

bool unchanged(const edgeflow::TensorSpec& spec) {
    return spec.dtype == EF_DTYPE_INT8 && spec.rank == 3 &&
        spec.shape[0] == 71 && spec.strides[0] == 73 &&
        spec.element_count == 79 && spec.byte_count == 83;
}

bool rejected(const ef_tensor_desc_t* descriptor, ef_status_t expected) {
    auto output = sentinel_spec();
    const ef_status_t result = edgeflow::validate_tensor_desc(descriptor, output);
    return result == expected && unchanged(output) &&
        edgeflow::error::message()[0] != '\0';
}

}  // namespace

int main() {
    unsigned char one_byte = 0;
    auto input = valid_desc(EF_DTYPE_FLOAT32, 4, &one_byte);
    input.shape[0] = 1;
    input.shape[1] = 3;
    input.shape[2] = 32;
    input.shape[3] = 32;
    input.data_size = 12288;
    edgeflow::TensorSpec spec;
    edgeflow::error::set(EF_INTERNAL_ERROR, "previous validation error");
    if (edgeflow::validate_tensor_desc(&input, spec) != EF_OK) return 1;
    if (edgeflow::error::message()[0] != '\0') return 22;
    if (spec.dtype != EF_DTYPE_FLOAT32 || spec.rank != 4 ||
        spec.element_count != 3072 || spec.byte_count != 12288) return 2;
    const std::size_t input_strides[] = {3072, 1024, 32, 1};
    for (std::size_t i = 0; i < 4; ++i) {
        if (spec.strides[i] != input_strides[i]) return 3;
    }

    input = valid_desc(EF_DTYPE_FLOAT32, 2, &one_byte);
    input.shape[0] = 1;
    input.shape[1] = 10;
    input.data_size = 40;
    if (edgeflow::validate_tensor_desc(&input, spec) != EF_OK ||
        spec.element_count != 10 || spec.byte_count != 40 ||
        spec.strides[0] != 10 || spec.strides[1] != 1) return 4;

    // Recognized metadata dtypes are accepted even if the current inference
    // runtime only supports Float32.
    auto recognized = valid_desc(EF_DTYPE_INT8, 1, &one_byte);
    recognized.shape[0] = 4;
    recognized.data_size = 4;
    if (edgeflow::validate_tensor_desc(&recognized, spec) != EF_OK ||
        spec.byte_count != 4 || edgeflow::is_runtime_supported_dtype(EF_DTYPE_INT8)) return 5;

    auto invalid = valid_desc(EF_DTYPE_FLOAT32, 1, &one_byte);
    invalid.shape[0] = 4;
    invalid.data_size = 16;
    struct LargerDescriptor { ef_tensor_desc_t prefix; std::uint64_t extension[2]; };
    LargerDescriptor larger{invalid, {1, 2}};
    larger.prefix.struct_size = sizeof(larger);
    if (edgeflow::validate_tensor_desc(&larger.prefix, spec) != EF_OK) return 6;

    if (!rejected(nullptr, EF_INVALID_ARGUMENT)) return 7;
    invalid = valid_desc(EF_DTYPE_FLOAT32, 1, &one_byte);
    invalid.struct_size = 0;
    if (!rejected(&invalid, EF_INVALID_ARGUMENT)) return 8;
    invalid = valid_desc(EF_DTYPE_FLOAT32, 1, &one_byte);
    invalid.struct_size = sizeof(invalid) - 1;
    if (!rejected(&invalid, EF_INVALID_ARGUMENT)) return 9;
    invalid = valid_desc(EF_DTYPE_FLOAT32, 1, &one_byte);
    invalid.struct_version++;
    if (!rejected(&invalid, EF_NOT_SUPPORTED)) return 10;
    invalid = valid_desc(EF_DTYPE_FLOAT32, 0, &one_byte);
    if (!rejected(&invalid, EF_INVALID_ARGUMENT)) return 11;
    invalid = valid_desc(EF_DTYPE_FLOAT32, EF_MAX_TENSOR_RANK + 1, &one_byte);
    if (!rejected(&invalid, EF_INVALID_ARGUMENT)) return 12;
    invalid = valid_desc(EF_DTYPE_UNKNOWN, 1, &one_byte);
    if (!rejected(&invalid, EF_INVALID_ARGUMENT)) return 13;
    invalid = valid_desc(EF_DTYPE_FLOAT32, 1, &one_byte);
    invalid.shape[0] = 0;
    if (!rejected(&invalid, EF_INVALID_ARGUMENT)) return 14;
    invalid.shape[0] = -1;
    if (!rejected(&invalid, EF_INVALID_ARGUMENT)) return 15;
    invalid = valid_desc(EF_DTYPE_FLOAT32, 1, nullptr);
    if (!rejected(&invalid, EF_INVALID_ARGUMENT)) return 16;
    invalid = valid_desc(EF_DTYPE_FLOAT32, 1, &one_byte);
    invalid.shape[0] = 4;
    invalid.data_size = 15;
    if (!rejected(&invalid, EF_INVALID_ARGUMENT)) return 17;
    invalid = valid_desc(EF_DTYPE_FLOAT32, 1, &one_byte);
    invalid.flags = 1;
    if (!rejected(&invalid, EF_NOT_SUPPORTED)) return 18;

    if constexpr (sizeof(std::size_t) < sizeof(std::int64_t)) {
        invalid = valid_desc(EF_DTYPE_INT8, 1, &one_byte);
        invalid.shape[0] = static_cast<std::int64_t>(
            std::numeric_limits<std::size_t>::max()) + 1;
        invalid.data_size = std::numeric_limits<std::size_t>::max();
        if (!rejected(&invalid, EF_INVALID_ARGUMENT)) return 19;
    }

    // Each factor is representable as size_t, but their product is not.
    invalid = valid_desc(EF_DTYPE_INT8, 2, &one_byte);
    if constexpr (std::numeric_limits<std::size_t>::digits >= 64) {
        invalid.shape[0] = INT64_C(4294967296);
        invalid.shape[1] = INT64_C(4294967296);
    } else {
        invalid.shape[0] = INT64_C(65536);
        invalid.shape[1] = INT64_C(65536);
    }
    invalid.data_size = std::numeric_limits<std::size_t>::max();
    if (!rejected(&invalid, EF_INVALID_ARGUMENT)) return 20;

    // Element count fits, but multiplying by the eight-byte dtype overflows.
    invalid = valid_desc(EF_DTYPE_INT64, 1, &one_byte);
    const std::size_t too_many_elements =
        std::numeric_limits<std::size_t>::max() / 8 + 1;
    invalid.shape[0] = static_cast<std::int64_t>(too_many_elements);
    invalid.data_size = std::numeric_limits<std::size_t>::max();
    if (!rejected(&invalid, EF_INVALID_ARGUMENT)) return 21;

    return 0;
}
