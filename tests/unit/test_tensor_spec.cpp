#include "tensor/tensor_spec.h"

#include <cstddef>
#include <type_traits>

static_assert(std::is_standard_layout<ef_tensor_desc_t>::value,
              "Tensor descriptor must be standard-layout");
static_assert(offsetof(ef_tensor_desc_t, struct_size) == 0,
              "Tensor descriptor size field offset changed");
static_assert(offsetof(ef_tensor_desc_t, struct_version) == sizeof(std::uint32_t),
              "Tensor descriptor version field offset changed");
static_assert(offsetof(ef_tensor_desc_t, dtype) == 2 * sizeof(std::uint32_t),
              "Tensor descriptor dtype offset changed");
static_assert(offsetof(ef_tensor_desc_t, rank) ==
                  offsetof(ef_tensor_desc_t, dtype) + sizeof(ef_dtype_t),
              "Tensor descriptor rank offset changed");
static_assert(offsetof(ef_tensor_desc_t, shape) > offsetof(ef_tensor_desc_t, rank),
              "Tensor descriptor shape ordering changed");
static_assert(offsetof(ef_tensor_desc_t, data) > offsetof(ef_tensor_desc_t, flags),
              "Tensor descriptor data field ordering changed");
static_assert(offsetof(ef_tensor_desc_t, data_size) > offsetof(ef_tensor_desc_t, data),
              "Tensor descriptor buffer-size ordering changed");

int main() {
    edgeflow::TensorSpec original;
    if (original.dtype != EF_DTYPE_UNKNOWN || original.rank != 0 ||
        original.element_count != 0 || original.byte_count != 0) return 1;

    original.dtype = EF_DTYPE_FLOAT32;
    original.rank = 2;
    original.shape[0] = 1;
    original.shape[1] = 10;
    original.strides[0] = 10;
    original.strides[1] = 1;
    original.element_count = 10;
    original.byte_count = 40;
    const edgeflow::TensorSpec copy = original;
    original.shape[1] = 11;
    return copy.shape[1] == 10 && copy.strides[0] == 10 &&
        copy.element_count == 10 && copy.byte_count == 40 ? 0 : 2;
}
