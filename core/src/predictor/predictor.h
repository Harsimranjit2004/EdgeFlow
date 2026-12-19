#pragma once

#include <memory>
#include <mutex>

#include <edgeflow/ef_status.h>

#include "adapter/execution_interface.h"
#include "buffer/buffer.h"
#include "engine/engine.h"
#include "engine/handle_types.h"
#include "tensor/tensor_spec.h"

namespace edgeflow {

// A configured inference endpoint: one engine reference, one execution
// implementation, and the input/output contract it promises.
//
// Synchronous by construction — no queue, no worker, no completion object. The
// mutex serializes calls because ExecutionInterface makes no thread-safety
// promise; it is not a scheduler.
class Predictor final : public HandleObject {
public:
    Predictor(std::shared_ptr<Engine> engine,
              std::shared_ptr<ExecutionInterface> execution);

    ~Predictor() override = default;

    Predictor(const Predictor&) = delete;
    Predictor& operator=(const Predictor&) = delete;
    Predictor(Predictor&&) = delete;
    Predictor& operator=(Predictor&&) = delete;

    [[nodiscard]]
    HandleType type() const noexcept override;

    [[nodiscard]]
    const TensorSpec& input_spec() const noexcept;

    [[nodiscard]]
    const TensorSpec& output_spec() const noexcept;

    // The engine this predictor is bound to. Internal: used by the C ABI to reach
    // the submission dispatcher; never exposed through a public header.
    [[nodiscard]]
    Engine& engine() const noexcept;

    // Idempotent. Throws whatever the execution implementation throws; the C
    // boundary translates it. A failed warm leaves the predictor unwarmed and
    // reports the failure instead of swallowing it.
    ef_status_t warm();

    // Executes one input whose size already matches input_spec().byte_count and
    // returns an owned output buffer. Expected failures are statuses; executor
    // exceptions propagate to the C boundary.
    ef_status_t predict(const Buffer& input, std::shared_ptr<Buffer>& output);

private:
    const std::shared_ptr<Engine> engine_;
    const std::shared_ptr<ExecutionInterface> execution_;

    // Declared after execution_ on purpose: the specs are read from it, so it
    // must already be constructed when these initializers run.
    const TensorSpec input_spec_;
    const TensorSpec output_spec_;

    std::mutex execution_mutex_;
    bool warmed_ = false;
};

}  // namespace edgeflow
