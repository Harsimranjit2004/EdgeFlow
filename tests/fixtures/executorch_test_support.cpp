// Test support for the ExecuTorch conformance test: installs the built-in
// model-path resolver so a pure-C caller can reach the real adapter. Like
// predictor_test_support.cpp this file is never part of the product library.
#include <edgeflow/edgeflow.h>

#include "adapter/executorch/register_builtin.h"

extern "C" int ef_test_install_executorch_resolver(void) {
    try {
        edgeflow::adapter::executorch::register_builtin_resolver();
    } catch (...) {
        return 1;
    }
    return 0;
}

extern "C" int ef_test_clear_executorch_resolver(void) {
    try {
        edgeflow::adapter::executorch::clear_builtin_resolver();
    } catch (...) {
        return 2;
    }
    return 0;
}
