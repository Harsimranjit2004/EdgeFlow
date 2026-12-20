// W4-A02 — ExecuTorch capability report (ADR-0007).
//
// Pure EdgeFlow-owned data: no ExecuTorch header or type is involved, so the
// report stays runtime-neutral and every claim carries the evidence that backs
// it. Build identity comes from the compiled constants (set by CMake from the
// pinned version and docs/evidence/m0-executorch-commit.txt).
#include "adapter/executorch/executorch_capabilities.h"

#include <string>

#include "tensor/dtype.h"

#ifndef EDGEFLOW_EXECUTORCH_VERSION
#define EDGEFLOW_EXECUTORCH_VERSION "1.5.0"
#endif

#ifndef EDGEFLOW_EXECUTORCH_COMMIT
#define EDGEFLOW_EXECUTORCH_COMMIT "unknown"
#endif

namespace edgeflow::adapter::executorch {
namespace {

// First 8 characters of the pinned commit (or "unknown" unchanged): part of the
// derived report_version so a build change cannot leave a stale report behind.
std::string short_commit(const std::string& commit) {
    return commit.size() > 8 ? commit.substr(0, 8) : commit;
}

}  // namespace

compat::RuntimeCapabilities make_executorch_capabilities(
    const std::string& runtime_version,
    const std::string& commit) {
    using compat::EvidenceState;

    compat::RuntimeCapabilities capabilities;
    capabilities.runtime_id = "executorch";
    capabilities.runtime_version = runtime_version;
    capabilities.report_version = runtime_version + "+" + short_commit(commit);
    capabilities.source = "EdgeFlow ExecuTorch adapter: runtime version " + runtime_version +
                          ", commit " + commit + " (prebuilt Debug archives)";

    capabilities.formats["pte"] = compat::make_evidence(
        EvidenceState::Supported,
        "FileDataLoader + Program::load path (EdgeFlowExecuTorchAdapterTest)");

    // Every known dtype gets an explicit answer so the drift guard can compare
    // this report against is_runtime_supported_dtype().
    for (ef_dtype_t dtype = EF_DTYPE_FLOAT32; dtype <= EF_DTYPE_BOOL; ++dtype) {
        if (is_runtime_supported_dtype(dtype)) {
            capabilities.dtypes[dtype] = compat::make_evidence(
                EvidenceState::Supported,
                "is_runtime_supported_dtype policy + EdgeFlowExecuTorchAdapterTest parity run "
                "(models/tinycnn.pte)");
        } else {
            capabilities.dtypes[dtype] = compat::make_evidence(
                EvidenceState::Unsupported,
                std::string("current core dtype policy: is_runtime_supported_dtype() is false for ") +
                    dtype_name(dtype));
        }
    }

    // operators stay empty on purpose: M0 has no approved operator inventory, so
    // every operator lookup must resolve to Unknown (ADR-0007 D7).

    capabilities.device_features["cpu"] = compat::make_evidence(
        EvidenceState::Supported,
        "host parity run of the ExecuTorch portable kernels (EdgeFlowExecuTorchAdapterTest)");
    // gpu / npu / dsp are absent: the adapter cannot prove absence, so they stay
    // Unknown through the lookup helper instead of being reported Unsupported.

    capabilities.priority = 0;
    return capabilities;
}

compat::RuntimeCapabilities executorch_runtime_capabilities() {
    return make_executorch_capabilities(EDGEFLOW_EXECUTORCH_VERSION, EDGEFLOW_EXECUTORCH_COMMIT);
}

}  // namespace edgeflow::adapter::executorch
