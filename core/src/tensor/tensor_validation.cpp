#include "tensor_validation.h"

#include "dtype.h"
#include "../error/error.h"

#include <cstddef>
#include <cstdint>
#include <limits>

namespace edgeflow {
namespace {

ef_status_t invalid(const char* message) noexcept {
    return error::set(EF_INVALID_ARGUMENT, message);
}

}  // namespace

ef_status_t validate_tensor_desc(
    const ef_tensor_desc_t* descriptor,
    TensorSpec& output
) noexcept {
    if (descriptor == nullptr) {
        return invalid("Tensor descriptor is null");
    }
    if (descriptor->struct_size < sizeof(ef_tensor_desc_t)) {
        return invalid("Tensor descriptor structure is too small");
    }
    if (descriptor->struct_version != EF_TENSOR_DESC_VERSION) {
        return error::set(EF_NOT_SUPPORTED, "Unsupported tensor descriptor version");
    }
    if (descriptor->rank == 0 || descriptor->rank > EF_MAX_TENSOR_RANK) {
        return invalid("Tensor rank is outside the supported range");
    }
    const std::size_t element_size = dtype_size(descriptor->dtype);
    if (element_size == 0) {
        return invalid("Tensor data type is unknown");
    }
    if (descriptor->flags != 0) {
        return error::set(EF_NOT_SUPPORTED, "Unsupported tensor flags or layout");
    }
    if (descriptor->data == nullptr) {
        return invalid("Tensor data pointer is null");
    }

    TensorSpec candidate;
    candidate.dtype = descriptor->dtype;
    candidate.rank = descriptor->rank;
    std::size_t element_count = 1;
    constexpr std::size_t max_size = std::numeric_limits<std::size_t>::max();

    for (std::size_t index = descriptor->rank; index > 0; --index) {
        const std::size_t dimension_index = index - 1;
        const std::int64_t signed_dimension = descriptor->shape[dimension_index];
        if (signed_dimension <= 0) {
            return invalid("Tensor dimensions must be positive");
        }
        const auto dimension_u64 = static_cast<std::uint64_t>(signed_dimension);
        if (dimension_u64 > static_cast<std::uintmax_t>(max_size)) {
            return invalid("Tensor dimension is not representable as size_t");
        }
        const std::size_t dimension = static_cast<std::size_t>(dimension_u64);
        candidate.shape[dimension_index] = signed_dimension;
        candidate.strides[dimension_index] = element_count;
        if (element_count > max_size / dimension) {
            return invalid("Tensor element count overflows size_t");
        }
        element_count *= dimension;
    }

    if (element_count > max_size / element_size) {
        return invalid("Tensor byte count overflows size_t");
    }
    const std::size_t byte_count = element_count * element_size;
    if (descriptor->data_size < byte_count) {
        return invalid("Tensor data buffer is smaller than its metadata requires");
    }

    candidate.element_count = element_count;
    candidate.byte_count = byte_count;
    output = candidate;
    error::clear();
    return EF_OK;
}

}  // namespace edgeflow
