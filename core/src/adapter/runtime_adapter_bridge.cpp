#include "adapter/runtime_adapter_bridge.h"

#include "error/status_error.h"

#include <stdexcept>
#include <string>
#include <utility>

namespace edgeflow {

namespace {

[[noreturn]] void fail(ef_status_t status, const std::string& message) {
    throw error::StatusError(status, message.empty() ? "runtime adapter failure" : message);
}

}  // namespace

RuntimeAdapterExecution::RuntimeAdapterExecution(std::unique_ptr<adapter::RuntimeAdapter> adapter)
    : adapter_(std::move(adapter)) {
    if (!adapter_) {
        throw std::invalid_argument("RuntimeAdapterExecution requires an adapter");
    }
}

RuntimeAdapterExecution::~RuntimeAdapterExecution() {
    if (adapter_ && adapter_->state() != adapter::AdapterState::Closed) {
        std::string ignored;
        adapter_->close(&ignored);
    }
}

const TensorSpec& RuntimeAdapterExecution::input_spec() const noexcept {
    return adapter_->input_spec();
}

const TensorSpec& RuntimeAdapterExecution::output_spec() const noexcept {
    return adapter_->output_spec();
}

void RuntimeAdapterExecution::warm() {
    std::string error;
    const ef_status_t status = adapter_->warm(&error);
    if (status != EF_OK) fail(status, error);
}

std::shared_ptr<Buffer> RuntimeAdapterExecution::execute(const Buffer& input) {
    std::shared_ptr<Buffer> output;
    std::string error;
    const ef_status_t status = adapter_->execute(input, &output, &error);
    if (status != EF_OK) fail(status, error);
    if (!output) {
        throw error::StatusError(EF_RUNTIME_ERROR, "runtime adapter returned no output");
    }
    return output;
}

}  // namespace edgeflow
