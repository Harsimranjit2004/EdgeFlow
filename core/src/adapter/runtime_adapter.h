#pragma once

#include <edgeflow/ef_runtime.h>

#include "buffer/buffer.h"
#include "tensor/tensor_spec.h"

#include <cstdint>
#include <memory>
#include <string>

namespace edgeflow::adapter {

struct AdapterIdentity {
    std::string runtime_id;
    std::string runtime_version;
    std::string build_id;
};

struct PinnedModelArtifact {
    std::string model_id;
    std::int64_t version = 0;
    std::string variant;
    std::string manifest_digest;
    std::string artifact_path;
    std::string artifact_sha256;
    std::uint64_t artifact_size = 0;
    std::string format;
};

enum class AdapterState {
    Created = 1,
    Validated = 2,
    Loaded = 3,
    Closed = 4,
};

// M3-A01 internal runtime adapter contract (ADR-0020).
//
// One adapter instance owns one runtime context/model load. Lifecycle:
//   Created --validate(pinned)--> Validated --load(same pinned)--> Loaded
//   any non-closed state --close--> Closed (idempotent)
// `validate` performs cheap pre-load checks on the pinned artifact identity
// (no expensive allocations); `load` loads that exact pinned artifact (must
// match the validated identity); `execute` is only valid in Loaded. `close`
// releases runtime objects in reverse order and is idempotent.
//
// Thread-safety: adapters themselves make no thread-safety promise — callers
// (Predictor / RuntimeAdapterExecution) serialize validate/load/warm/execute/
// close. No callbacks with ambiguous lifetime cross this seam. All methods
// return EdgeFlow statuses plus a bounded safe cause string; vendor types stay
// inside the concrete adapter implementation.
class RuntimeAdapter {
public:
    virtual ~RuntimeAdapter() = default;

    virtual AdapterIdentity identity() const = 0;

    // Safe in Created/Validated/Loaded; returns EF_INVALID_STATE after close.
    virtual ef_status_t probe(
        ef_runtime_capabilities_t* out_capabilities,
        std::string* error) = 0;

    // Cheap validation of a pinned artifact; Created/Validated -> Validated.
    virtual ef_status_t validate(
        const PinnedModelArtifact& artifact,
        std::string* error) = 0;

    // Loads the exact validated pinned artifact; Validated -> Loaded.
    virtual ef_status_t load(
        const PinnedModelArtifact& artifact,
        std::string* error) = 0;

    // Valid only in Loaded.
    virtual const TensorSpec& input_spec() const = 0;
    virtual const TensorSpec& output_spec() const = 0;
    virtual ef_status_t warm(std::string* error) = 0;

    // Borrows input for the call; returns a new independently owned Buffer.
    // Valid only in Loaded; on failure *out_output is reset and no partial
    // output escapes.
    virtual ef_status_t execute(
        const Buffer& input,
        std::shared_ptr<Buffer>* out_output,
        std::string* error) = 0;

    // Idempotent close; releases runtime objects in reverse dependency order.
    virtual ef_status_t close(std::string* error) = 0;

    virtual AdapterState state() const = 0;
};

// Process-wide runtime adapter provider (installed by the ExecuTorch adapter
// translation unit so the core library never links a runtime).
using RuntimeAdapterFactory = std::unique_ptr<RuntimeAdapter> (*)();
using RuntimeCapabilityProbe = void (*)(ef_runtime_capabilities_t* out_capabilities);

}  // namespace edgeflow::adapter
