#pragma once

#include "adapter/execution_interface.h"
#include "adapter/runtime_adapter.h"

#include <memory>

namespace edgeflow {

// Bridges the M3 RuntimeAdapter lifecycle seam onto the M0 ExecutionInterface
// consumed by Predictor. Predictor serializes calls; the bridge itself adds no
// lock. On destruction it closes the adapter if it was not already closed.
class RuntimeAdapterExecution final : public ExecutionInterface {
public:
    explicit RuntimeAdapterExecution(std::unique_ptr<adapter::RuntimeAdapter> adapter);
    ~RuntimeAdapterExecution() override;

    RuntimeAdapterExecution(const RuntimeAdapterExecution&) = delete;
    RuntimeAdapterExecution& operator=(const RuntimeAdapterExecution&) = delete;

    const TensorSpec& input_spec() const noexcept override;
    const TensorSpec& output_spec() const noexcept override;
    void warm() override;
    std::shared_ptr<Buffer> execute(const Buffer& input) override;

private:
    std::unique_ptr<adapter::RuntimeAdapter> adapter_;
};

}  // namespace edgeflow
