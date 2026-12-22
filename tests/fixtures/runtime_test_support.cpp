// M3 test support: registers the built-in ExecuTorch runtime provider (adapter
// factory + capability probe) for public C conformance tests. Never part of the
// product library.
#include <edgeflow/edgeflow.h>

#include "adapter/executorch/register_runtime.h"

extern "C" int ef_test_register_runtime_provider(void) {
    try {
        edgeflow::adapter::executorch::register_builtin_runtime_provider();
    } catch (...) {
        return 1;
    }
    return 0;
}

extern "C" int ef_test_clear_runtime_provider(void) {
    try {
        edgeflow::adapter::executorch::clear_builtin_runtime_provider();
    } catch (...) {
        return 2;
    }
    return 0;
}
