#pragma once

#include <edgeflow/ef_runtime.h>

#include "adapter/runtime_adapter.h"
#include "buffer/buffer.h"
#include "tensor/tensor_spec.h"

#include <memory>
#include <string>

namespace edgeflow::adapter::executorch {

// M3-A04 production adapter: ExecuTorch behind the M3 RuntimeAdapter seam.
// ExecuTorch headers/types stay inside the .cpp (via ExecuTorchAdapter's Impl).
// Lifecycle: Created -> Validated -> Loaded -> Closed (close idempotent).
// Not thread-safe; Predictor / callers serialize calls.
class ExecuTorchRuntimeAdapter final : public RuntimeAdapter {
public:
    ExecuTorchRuntimeAdapter();
    ~ExecuTorchRuntimeAdapter() override;

    ExecuTorchRuntimeAdapter(const ExecuTorchRuntimeAdapter&) = delete;
    ExecuTorchRuntimeAdapter& operator=(const ExecuTorchRuntimeAdapter&) = delete;

    AdapterIdentity identity() const override;
    ef_status_t probe(ef_runtime_capabilities_t* out_capabilities, std::string* error) override;
    ef_status_t validate(const PinnedModelArtifact& artifact, std::string* error) override;
    ef_status_t load(const PinnedModelArtifact& artifact, std::string* error) override;

    const TensorSpec& input_spec() const override;
    const TensorSpec& output_spec() const override;
    ef_status_t warm(std::string* error) override;
    ef_status_t execute(
        const Buffer& input,
        std::shared_ptr<Buffer>* out_output,
        std::string* error) override;
    ef_status_t close(std::string* error) override;
    AdapterState state() const override;

private:
    AdapterState state_ = AdapterState::Created;
    AdapterIdentity identity_;
    PinnedModelArtifact validated_;
    std::unique_ptr<class ExecuTorchAdapter> execution_;
    TensorSpec input_spec_;
    TensorSpec output_spec_;
};

std::unique_ptr<RuntimeAdapter> create_executorch_runtime_adapter();

}  // namespace edgeflow::adapter::executorch
