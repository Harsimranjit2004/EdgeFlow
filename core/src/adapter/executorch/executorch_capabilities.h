#pragma once

#include <edgeflow/ef_runtime.h>

#include <string>

#include "compat/compatibility.h"

namespace edgeflow::adapter::executorch {

// ADR-0007 — normalized, runtime-neutral capability report for this
// ExecuTorch build. No ExecuTorch header or type is involved: the report uses
// the W4-A01 compat vocabulary only, so a lookup that the adapter cannot prove
// stays Unknown instead of becoming support.
//
// Report identity: runtime_id "executorch", runtime_version from the CMake
// build (EDGEFLOW_EXECUTORCH_VERSION), report_version "<version>+<commit[0..8]>"
// derived from docs/evidence/m0-executorch-commit.txt so a build change cannot
// leave a stale report behind.
//
// The record is built and returned by value on every call; the caller owns it
// and nothing process-wide is cached. Internal only: never declared from
// core/include/edgeflow/.
compat::RuntimeCapabilities executorch_runtime_capabilities();

// M3-A02/A04 provenance-bearing capability snapshot (runtime-neutral C ABI
// struct; snapshot_key is computed by ef_runtime_probe_capabilities/finalize).
ef_runtime_capabilities_t executorch_runtime_capability_snapshot();

// Same report for an explicit build identity. Lets tests prove that a version
// or commit change produces a different report_version, and that the record is
// a pure function of its inputs.
compat::RuntimeCapabilities make_executorch_capabilities(
    const std::string& runtime_version,
    const std::string& commit);

}  // namespace edgeflow::adapter::executorch
