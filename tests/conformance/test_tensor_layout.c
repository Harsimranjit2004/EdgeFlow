#include <edgeflow/edgeflow.h>

#include <stddef.h>
#include <stdio.h>

_Static_assert(EF_MAX_TENSOR_RANK == 8u, "Unexpected maximum tensor rank");
_Static_assert(EF_TENSOR_DESC_VERSION == 1u, "Unexpected tensor descriptor version");
_Static_assert(offsetof(ef_tensor_desc_t, struct_size) == 0,
               "Tensor struct_size must be first");
_Static_assert(offsetof(ef_tensor_desc_t, struct_version) == sizeof(uint32_t),
               "Tensor version field layout changed");
_Static_assert(offsetof(ef_tensor_desc_t, dtype) == 2 * sizeof(uint32_t),
               "Tensor dtype field layout changed");
_Static_assert(offsetof(ef_tensor_desc_t, rank) ==
                   offsetof(ef_tensor_desc_t, dtype) + sizeof(ef_dtype_t),
               "Tensor rank field layout changed");
_Static_assert(offsetof(ef_tensor_desc_t, shape) > offsetof(ef_tensor_desc_t, rank),
               "Tensor shape field ordering changed");
_Static_assert(offsetof(ef_tensor_desc_t, flags) >=
                   offsetof(ef_tensor_desc_t, shape) +
                       EF_MAX_TENSOR_RANK * sizeof(int64_t),
               "Tensor flags field overlaps shape");
_Static_assert(offsetof(ef_tensor_desc_t, data) > offsetof(ef_tensor_desc_t, flags),
               "Tensor data field ordering changed");
_Static_assert(offsetof(ef_tensor_desc_t, data_size) >=
                   offsetof(ef_tensor_desc_t, data) + sizeof(void*),
               "Tensor data_size field overlaps data pointer");
_Static_assert(sizeof(ef_tensor_desc_t) >=
                   offsetof(ef_tensor_desc_t, data_size) + sizeof(size_t),
               "Tensor descriptor is truncated");

int main(void) {
    ef_tensor_desc_t descriptor = {0};
    descriptor.struct_size = sizeof(descriptor);
    descriptor.struct_version = EF_TENSOR_DESC_VERSION;
    descriptor.dtype = EF_DTYPE_FLOAT32;
    descriptor.rank = 4;
    descriptor.shape[0] = 1;
    descriptor.shape[1] = 3;
    descriptor.shape[2] = 32;
    descriptor.shape[3] = 32;
    printf("ef_tensor_desc_t: size=%zu alignment=%zu offsets={struct_size:%zu, struct_version:%zu, dtype:%zu, rank:%zu, shape:%zu, flags:%zu, data:%zu, data_size:%zu}\n",
           sizeof(ef_tensor_desc_t), _Alignof(ef_tensor_desc_t),
           offsetof(ef_tensor_desc_t, struct_size),
           offsetof(ef_tensor_desc_t, struct_version),
           offsetof(ef_tensor_desc_t, dtype),
           offsetof(ef_tensor_desc_t, rank),
           offsetof(ef_tensor_desc_t, shape),
           offsetof(ef_tensor_desc_t, flags),
           offsetof(ef_tensor_desc_t, data),
           offsetof(ef_tensor_desc_t, data_size));
    return descriptor.struct_size == sizeof(ef_tensor_desc_t) ? 0 : 1;
}
