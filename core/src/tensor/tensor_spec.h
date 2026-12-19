#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include <edgeflow/ef_types.h>

namespace edgeflow {

struct TensorSpec {
    ef_dtype_t dtype = EF_DTYPE_UNKNOWN;

    std::uint32_t rank = 0;

    std::array<
        std::int64_t,
        EF_MAX_TENSOR_RANK
    > shape{};

    std::array<
        std::size_t,
        EF_MAX_TENSOR_RANK
    > strides{};

    std::size_t element_count = 0;

    std::size_t byte_count = 0;
};

// Exact-contract comparison used before execution: dtype, rank, the dimensions
// that are actually meaningful, and the derived byte count. Shape entries beyond
// `rank` are ignored on purpose — they are not part of the contract.
inline bool tensor_specs_match(
    const TensorSpec& expected,
    const TensorSpec& actual
) noexcept {
    if (expected.dtype != actual.dtype) return false;
    if (expected.rank != actual.rank) return false;
    if (expected.byte_count != actual.byte_count) return false;
    for (std::uint32_t index = 0; index < expected.rank && index < EF_MAX_TENSOR_RANK; ++index) {
        if (expected.shape[index] != actual.shape[index]) return false;
    }
    return true;
}

}
