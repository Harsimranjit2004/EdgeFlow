// Test support for the C conformance tests: registers the fixture executor on a
// real engine so a pure-C caller can exercise the predictor path. This file is
// never part of the product library, so none of it reaches the public ABI.
#include <edgeflow/edgeflow.h>

#include "api/handle_registry.h"
#include "engine/engine.h"
#include "fixtures/mock_executor.h"

#include <memory>

extern "C" int ef_test_install_mock_executor(ef_engine_t* engine) {
    auto reference = edgeflow::api::acquire_engine(engine);
    if (!reference) return 1;

    try {
        reference->register_executor(
            "mock",
            []() -> std::shared_ptr<edgeflow::ExecutionInterface> {
                return std::make_shared<edgeflow::testing::MockExecutor>();
            });
    } catch (...) {
        return 2;
    }
    return 0;
}
