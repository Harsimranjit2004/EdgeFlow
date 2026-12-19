#pragma once

#include "tensor_spec.h"

#include <edgeflow/ef_status.h>
#include <edgeflow/ef_types.h>

namespace edgeflow {

// Validates metadata only; never reads or writes descriptor->data.
// On failure, output is left unchanged.
ef_status_t validate_tensor_desc(
    const ef_tensor_desc_t* descriptor,
    TensorSpec& output
) noexcept;

}  // namespace edgeflow
