#pragma once

namespace edgeflow::adapter::executorch {

// Installs the built-in engine resolver that maps a model path
// (".../model.pte") to an ExecuTorchAdapter. Idempotent. Internal only: not a
// public symbol, never declared from core/include/edgeflow/.
void register_builtin_resolver();

// Removes the resolver. Tests only, so one binary can prove both the resolvable
// and the unresolved path.
void clear_builtin_resolver();

}  // namespace edgeflow::adapter::executorch
