#pragma once

#include <edgeflow/ef_status.h>

#include <executorch/runtime/core/error.h>

namespace edgeflow::adapter::executorch {

// Maps an ExecuTorch runtime error onto the stable EdgeFlow status vocabulary.
// Never maps a failure to EF_OK, and never leaks an ExecuTorch enumerator
// through the C boundary (ADR-0005).
ef_status_t map_et_error(::executorch::runtime::Error error) noexcept;

}  // namespace edgeflow::adapter::executorch
