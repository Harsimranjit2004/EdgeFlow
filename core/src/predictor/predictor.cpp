#include "predictor.h"

#include "error/error.h"

#include <stdexcept>
#include <utility>

namespace edgeflow {
namespace {

// Dependencies are validated in the initializer list, before any member reads
// them. A null check in the constructor body would run after input_spec_ had
// already dereferenced the executor.
std::shared_ptr<Engine> require_engine(std::shared_ptr<Engine> engine) {
    if (!engine) {
        throw std::invalid_argument("Predictor requires an engine");
    }
    return engine;
}

std::shared_ptr<ExecutionInterface> require_execution(
    std::shared_ptr<ExecutionInterface> execution
) {
    if (!execution) {
        throw std::invalid_argument("Predictor requires an execution implementation");
    }
    return execution;
}

}  // namespace

Predictor::Predictor(std::shared_ptr<Engine> engine,
                     std::shared_ptr<ExecutionInterface> execution)
    : engine_(require_engine(std::move(engine))),
      execution_(require_execution(std::move(execution))),
      input_spec_(execution_->input_spec()),
      output_spec_(execution_->output_spec()) {}

HandleType Predictor::type() const noexcept {
    return HandleType::Predictor;
}

const TensorSpec& Predictor::input_spec() const noexcept {
    return input_spec_;
}

const TensorSpec& Predictor::output_spec() const noexcept {
    return output_spec_;
}

Engine& Predictor::engine() const noexcept {
    return *engine_;
}

ef_status_t Predictor::warm() {
    std::lock_guard<std::mutex> lock(execution_mutex_);
    if (warmed_) {
        return EF_OK;
    }
    // Deliberately not caught: a failed warm must reach the caller as a status,
    // not be swallowed into a false success.
    execution_->warm();
    warmed_ = true;
    return EF_OK;
}

ef_status_t Predictor::predict(const Buffer& input, std::shared_ptr<Buffer>& output) {
    output.reset();
    if (input.size() != input_spec_.byte_count) {
        return error::set(
            EF_INVALID_ARGUMENT,
            "Input buffer size does not match the predictor contract");
    }

    std::lock_guard<std::mutex> lock(execution_mutex_);

    auto result = execution_->execute(input);
    if (!result) {
        return error::set(
            EF_RUNTIME_ERROR,
            "Execution implementation produced no output");
    }
    if (result->size() != output_spec_.byte_count) {
        return error::set(
            EF_RUNTIME_ERROR,
            "Execution implementation produced an unexpected output size");
    }

    output = std::move(result);
    return EF_OK;
}

}  // namespace edgeflow
