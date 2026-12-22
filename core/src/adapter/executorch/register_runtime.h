#pragma once

namespace edgeflow::adapter::executorch {

// M3-A04: registers the production ExecuTorch runtime adapter and capability
// probe with the process-wide M3 runtime provider. Internal seam only; no
// public vendor selector is exported through the C ABI.
void register_builtin_runtime_provider();
void clear_builtin_runtime_provider();

}  // namespace edgeflow::adapter::executorch
