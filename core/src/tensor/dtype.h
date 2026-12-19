#pragma once

#include <cstddef>
#include <edgeflow/ef_types.h>


namespace edgeflow{

std::size_t dtype_size(
    ef_dtype_t dtype
) noexcept;

bool is_known_dtype(
    ef_dtype_t dtype
) noexcept;

// Recognition describes the ABI value only; it does not promise a runtime kernel.
bool is_runtime_supported_dtype(
    ef_dtype_t dtype
) noexcept;

const char* dtype_name(
    ef_dtype_t dtype
) noexcept;
}
