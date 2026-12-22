#include "pipeline/pipeline_internal.h"

#include <cmath>
#include <cstring>
#include <limits>

namespace edgeflow::pipeline {
namespace {

bool spec_matches_decl(const TensorSpec& spec, const Port& port) {
    return tensor_specs_match(port.spec, spec);
}

}  // namespace

ValueRouter::ValueRouter(uint64_t max_live_bytes, uint32_t max_live_values)
    : max_live_bytes_(max_live_bytes), max_live_values_(max_live_values) {}

ValueRouter::~ValueRouter() { release_all(); }

void ValueRouter::set_limits(uint64_t max_live_bytes, uint32_t max_live_values) {
    std::lock_guard<std::mutex> lock(mutex_);
    max_live_bytes_ = max_live_bytes;
    max_live_values_ = max_live_values;
}

ef_status_t ValueRouter::publish(
    uint64_t key_value,
    const TensorSpec& spec,
    std::shared_ptr<Buffer> buffer,
    uint32_t consumer_count,
    bool retain_for_output,
    std::string* error) {
    if (!buffer) {
        if (error) *error = "null value buffer";
        return EF_INVALID_ARGUMENT;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (values_.find(key_value) != values_.end()) {
        if (error) *error = "duplicate value publication";
        return EF_INVALID_STATE;
    }
    if (live_values_ + 1 > max_live_values_) {
        if (error) *error = "live intermediate value count budget exceeded";
        return EF_QUOTA;
    }
    const uint64_t bytes = static_cast<uint64_t>(buffer->size());
    if (bytes > max_live_bytes_ || live_bytes_ > max_live_bytes_ - bytes) {
        if (error) *error = "live intermediate byte budget exceeded";
        return EF_QUOTA;
    }
    GraphValue value;
    value.spec = spec;
    value.buffer = std::move(buffer);
    value.remaining_consumers = consumer_count;
    value.retained_for_output = retain_for_output;
    value.published = true;
    value.contract_id = spec_digest(spec);
    values_.emplace(key_value, std::move(value));
    live_bytes_ += bytes;
    live_values_++;
    total_published_++;
    return EF_OK;
}

std::shared_ptr<GraphValue> ValueRouter::acquire(uint64_t key_value) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = values_.find(key_value);
    if (it == values_.end()) return nullptr;
    // Return a shallow shared view; buffers are referenced by shared_ptr copies.
    auto view = std::make_shared<GraphValue>();
    view->spec = it->second.spec;
    view->buffer = it->second.buffer;
    view->contract_id = it->second.contract_id;
    view->remaining_consumers = it->second.remaining_consumers;
    view->retained_for_output = it->second.retained_for_output;
    view->published = true;
    return view;
}

bool ValueRouter::release_consumer(uint64_t key_value, std::string* error) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = values_.find(key_value);
    if (it == values_.end()) {
        if (error) *error = "value cannot be released: missing or already released";
        return false;
    }
    if (it->second.remaining_consumers == 0) {
        if (error) *error = "value release would underflow consumer count";
        return false;
    }
    it->second.remaining_consumers--;
    if (it->second.remaining_consumers == 0 && !it->second.retained_for_output) {
        live_bytes_ -= static_cast<uint64_t>(it->second.buffer->size());
        live_values_--;
        total_released_++;
        values_.erase(it);
    }
    if (error) error->clear();
    return true;
}

void ValueRouter::retain_for_output(uint64_t key_value) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = values_.find(key_value);
    if (it != values_.end()) it->second.retained_for_output = true;
}

std::shared_ptr<Buffer> ValueRouter::take_terminal(uint64_t key_value) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = values_.find(key_value);
    if (it == values_.end()) return nullptr;
    if (!it->second.retained_for_output) return nullptr;
    std::shared_ptr<Buffer> buffer = it->second.buffer;
    it->second.retained_for_output = false;
    if (it->second.remaining_consumers == 0) {
        live_bytes_ -= static_cast<uint64_t>(buffer->size());
        live_values_--;
        total_released_++;
        values_.erase(it);
    }
    return buffer;
}

void ValueRouter::release_all() {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& entry : values_) {
        total_released_++;
    }
    values_.clear();
    live_bytes_ = 0;
    live_values_ = 0;
}

bool ValueRouter::value_available(uint64_t key_value) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return values_.find(key_value) != values_.end();
}

ef_status_t execute_pure_op(
    const PlanNode& node,
    const std::vector<std::shared_ptr<Buffer>>& inputs,
    const std::vector<bool>& input_present,
    const std::vector<TensorSpec>& input_specs,
    std::shared_ptr<Buffer>* out_output,
    std::string* error) {
    if (out_output == nullptr) return EF_INVALID_ARGUMENT;
    out_output->reset();
    if (node.outputs.size() != 1 || node.inputs.size() != inputs.size()) {
        if (error) *error = "op input/output arity mismatch";
        return EF_INVALID_ARGUMENT;
    }
    const TensorSpec& out_spec = node.outputs[0].spec;
    if (node.kind == NodeKind::Op && node.op_name == "identity") {
        if (input_present.size() != 1 || !input_present[0] || !inputs[0] ||
            input_specs.size() != 1 || !spec_matches_decl(input_specs[0], node.outputs[0]) ||
            inputs[0]->size() != out_spec.byte_count) {
            if (error) *error = "identity input contract mismatch";
            return EF_RUNTIME_ERROR;
        }
        *out_output = inputs[0]; // internal immutable EdgeFlow-owned buffer, refcount shared
        return EF_OK;
    }
    if (node.kind == NodeKind::Op && node.op_name == "scale_bias") {
        if (input_present.size() != 1 || !input_present[0] || !inputs[0] ||
            input_specs.size() != 1 || !spec_matches_decl(input_specs[0], node.inputs[0]) ||
            inputs[0]->size() != node.inputs[0].spec.byte_count) {
            if (error) *error = "scale_bias input contract mismatch";
            return EF_RUNTIME_ERROR;
        }
        auto output = Buffer::allocate(out_spec.byte_count);
        if (!output) {
            if (error) *error = "output allocation failed";
            return EF_OUT_OF_MEMORY;
        }
        const auto* source = reinterpret_cast<const float*>(inputs[0]->data());
        auto* destination = reinterpret_cast<float*>(BufferAccess::mutable_data(*output));
        const size_t count = out_spec.byte_count / sizeof(float);
        const float scale = node.params[0];
        const float bias = node.params[1];
        for (size_t i = 0; i < count; ++i) {
            destination[i] = source[i] * scale + bias;
        }
        *out_output = std::move(output);
        return EF_OK;
    }
    if (node.kind == NodeKind::Aggregate && node.op_name == "sum") {
        auto output = Buffer::allocate(out_spec.byte_count);
        if (!output) {
            if (error) *error = "output allocation failed";
            return EF_OUT_OF_MEMORY;
        }
        auto* destination = reinterpret_cast<float*>(BufferAccess::mutable_data(*output));
        const size_t count = out_spec.byte_count / sizeof(float);
        for (size_t i = 0; i < count; ++i) destination[i] = 0.0f;
        size_t present = 0;
        // Deterministic declared input-port order, independent of completion order.
        for (size_t i = 0; i < node.inputs.size(); ++i) {
            if (i >= input_present.size() || !input_present[i]) continue;
            if (!inputs[i] || i >= input_specs.size() ||
                !spec_matches_decl(input_specs[i], node.inputs[i]) ||
                inputs[i]->size() != node.inputs[i].spec.byte_count) {
                if (error) *error = "aggregate input contract mismatch";
                return EF_RUNTIME_ERROR;
            }
            const auto* source = reinterpret_cast<const float*>(inputs[i]->data());
            for (size_t j = 0; j < count; ++j) destination[j] += source[j];
            present++;
        }
        if (present == 0) {
            if (error) *error = "aggregate has no present inputs";
            return EF_INVALID_STATE;
        }
        *out_output = std::move(output);
        if (error) error->clear();
        return EF_OK;
    }
    if (error) *error = "unsupported pure operation";
    return EF_NOT_SUPPORTED;
}

}  // namespace edgeflow::pipeline
