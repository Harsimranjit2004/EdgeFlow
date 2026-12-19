#pragma once

#include "adapter/execution_interface.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstring>
#include <memory>
#include <mutex>
#include <stdexcept>

namespace edgeflow::testing {

// A deterministic execution implementation: one Float32 pair in, their sum out.
// The failure modes exist so the Predictor contract can be tested against the
// four ways an executor can misbehave.
class MockExecutor final : public ExecutionInterface {
public:
    enum class Failure {
        None,
        ThrowOnWarm,
        ThrowOnExecute,
        NullOutput,
        ShortOutput
    };

    explicit MockExecutor(Failure failure = Failure::None)
        : failure_(failure) {}

    const TensorSpec& input_spec() const noexcept override { return input_spec_; }
    const TensorSpec& output_spec() const noexcept override { return output_spec_; }

    void warm() override {
        warm_calls_.fetch_add(1, std::memory_order_relaxed);
        if (failure_ == Failure::ThrowOnWarm) {
            throw std::runtime_error("mock executor: warm failed");
        }
    }

    std::shared_ptr<Buffer> execute(const Buffer& input) override {
        execute_calls_.fetch_add(1, std::memory_order_relaxed);
        if (failure_ == Failure::ThrowOnExecute) {
            throw std::runtime_error("mock executor: execute failed");
        }
        if (failure_ == Failure::NullOutput) {
            return nullptr;
        }

        float sum = 0.0f;
        const std::size_t count = input.size() / sizeof(float);
        for (std::size_t index = 0; index < count; ++index) {
            float value = 0.0f;
            std::memcpy(&value, input.data() + index * sizeof(float), sizeof(float));
            sum += value;
        }

        if (failure_ == Failure::ShortOutput) {
            // Deliberately too small: the Predictor must reject it, never publish it.
            return Buffer::allocate(sizeof(float) / 2);
        }

        auto output = Buffer::allocate(sizeof(float));
        float* destination = reinterpret_cast<float*>(BufferAccess::mutable_data(*output));
        *destination = sum;
        return output;
    }

    int warm_calls() const noexcept { return warm_calls_.load(std::memory_order_relaxed); }
    int execute_calls() const noexcept { return execute_calls_.load(std::memory_order_relaxed); }

private:
    static TensorSpec make_input_spec() {
        TensorSpec spec;
        spec.dtype = EF_DTYPE_FLOAT32;
        spec.rank = 1;
        spec.shape[0] = 2;
        spec.element_count = 2;
        spec.byte_count = 2 * sizeof(float);
        return spec;
    }

    static TensorSpec make_output_spec() {
        TensorSpec spec;
        spec.dtype = EF_DTYPE_FLOAT32;
        spec.rank = 1;
        spec.shape[0] = 1;
        spec.element_count = 1;
        spec.byte_count = sizeof(float);
        return spec;
    }

    const Failure failure_;
    const TensorSpec input_spec_ = make_input_spec();
    const TensorSpec output_spec_ = make_output_spec();

    std::atomic<int> warm_calls_{0};
    std::atomic<int> execute_calls_{0};
};

// Blocks inside execute() until release() is called, so a test can hold the
// worker in a known state and observe what the queue does behind it.
class BlockingExecutor final : public ExecutionInterface {
public:
    const TensorSpec& input_spec() const noexcept override { return input_spec_; }
    const TensorSpec& output_spec() const noexcept override { return output_spec_; }

    void warm() override {}

    std::shared_ptr<Buffer> execute(const Buffer& input) override {
        (void)input;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            entered_ = true;
        }
        entered_condition_.notify_all();

        {
            std::unique_lock<std::mutex> lock(mutex_);
            condition_.wait(lock, [this] { return released_; });
        }

        execute_calls_.fetch_add(1, std::memory_order_relaxed);
        auto output = Buffer::allocate(sizeof(float));
        float* destination = reinterpret_cast<float*>(BufferAccess::mutable_data(*output));
        *destination = 1.0f;
        return output;
    }

    void release() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            released_ = true;
        }
        condition_.notify_all();
    }

    bool wait_until_entered(std::chrono::milliseconds timeout) {
        std::unique_lock<std::mutex> lock(mutex_);
        return entered_condition_.wait_for(lock, timeout, [this] { return entered_; });
    }

    int execute_calls() const noexcept { return execute_calls_.load(std::memory_order_relaxed); }

private:
    static TensorSpec make_input_spec() {
        TensorSpec spec;
        spec.dtype = EF_DTYPE_FLOAT32;
        spec.rank = 1;
        spec.shape[0] = 2;
        spec.element_count = 2;
        spec.byte_count = 2 * sizeof(float);
        return spec;
    }

    static TensorSpec make_output_spec() {
        TensorSpec spec;
        spec.dtype = EF_DTYPE_FLOAT32;
        spec.rank = 1;
        spec.shape[0] = 1;
        spec.element_count = 1;
        spec.byte_count = sizeof(float);
        return spec;
    }

    const TensorSpec input_spec_ = make_input_spec();
    const TensorSpec output_spec_ = make_output_spec();

    std::mutex mutex_;
    std::condition_variable condition_;
    std::condition_variable entered_condition_;
    bool entered_ = false;
    bool released_ = false;
    std::atomic<int> execute_calls_{0};
};

}  // namespace edgeflow::testing
