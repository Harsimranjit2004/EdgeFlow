// W3-A01 — adapter boundary contract test.
//
// Drives the runtime-neutral ExecutionInterface seam with a fake adapter before
// any runtime (ExecuTorch) is linked. It compiles with no ExecuTorch include
// directory on purpose: if the seam ever needed a runtime header, this target
// would stop compiling.
#include "adapter/execution_interface.h"
#include "api/handle_registry.h"
#include "buffer/buffer.h"
#include "engine/engine.h"
#include "error/error.h"
#include "error/exception_boundary.h"
#include "fixtures/mock_executor.h"
#include "predictor/predictor.h"
#include "tensor/dtype.h"
#include "tensor/tensor_spec.h"
#include "tensor/tensor_validation.h"

#include <cstring>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>

namespace {

void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

edgeflow::EngineConfig make_config() {
    return edgeflow::EngineConfig{2, "adapter-contract-root", 0};
}

// An implementation of the seam that uses only EdgeFlow types. Its existence is
// the compile-time proof that the seam needs no runtime header.
class FakeAdapter final : public edgeflow::ExecutionInterface {
public:
    const edgeflow::TensorSpec& input_spec() const noexcept override { return input_spec_; }
    const edgeflow::TensorSpec& output_spec() const noexcept override { return output_spec_; }

    void warm() override { ++warm_calls; }

    std::shared_ptr<edgeflow::Buffer> execute(const edgeflow::Buffer& input) override {
        ++execute_calls;
        float value = 0.0f;
        std::memcpy(&value, input.data(), sizeof(value));
        auto output = edgeflow::Buffer::allocate(sizeof(float));
        *reinterpret_cast<float*>(edgeflow::BufferAccess::mutable_data(*output)) = value * 2.0f;
        return output;
    }

    int warm_calls = 0;
    int execute_calls = 0;

private:
    static edgeflow::TensorSpec make_spec() {
        edgeflow::TensorSpec spec;
        spec.dtype = EF_DTYPE_FLOAT32;
        spec.rank = 1;
        spec.shape[0] = 1;
        spec.element_count = 1;
        spec.byte_count = sizeof(float);
        return spec;
    }

    edgeflow::TensorSpec input_spec_ = make_spec();
    edgeflow::TensorSpec output_spec_ = make_spec();
};

}  // namespace

int main() {
    using namespace edgeflow;
    using edgeflow::api::acquire_buffer;
    using edgeflow::api::acquire_predictor;
    using edgeflow::api::active_buffer_count;
    using edgeflow::api::active_predictor_count;
    using edgeflow::api::register_buffer;
    using edgeflow::api::register_predictor;
    using edgeflow::api::release_buffer;
    using edgeflow::api::release_predictor;
    using edgeflow::testing::MockExecutor;

    static_assert(std::is_abstract_v<ExecutionInterface>,
                  "the seam must stay an abstract interface");
    static_assert(!std::is_copy_constructible_v<ExecutionInterface>,
                  "the seam must not be copyable");

    try {
        // --- 1. the seam is implementable with EdgeFlow types only ------------
        auto engine = std::make_shared<Engine>(make_config());
        auto adapter = std::make_shared<FakeAdapter>();
        engine->register_executor("fake", [adapter] { return adapter; });

        check(engine->create_executor("fake") == adapter,
              "registered factory did not produce the adapter");
        check(engine->create_executor("missing") == nullptr,
              "unknown name did not resolve to null");
        check(engine->create_executor("") == nullptr,
              "empty name did not resolve to null");

        // --- 2. valid lifecycle through the seam ------------------------------
        Predictor predictor(engine, adapter);
        check(predictor.input_spec().byte_count == sizeof(float),
              "predictor did not copy the adapter input contract");
        check(predictor.warm() == EF_OK, "first warm failed");
        check(predictor.warm() == EF_OK, "second warm failed");
        check(adapter->warm_calls == 1, "warm was not idempotent");

        float one = 1.5f;
        auto input = Buffer::copy_from(&one, sizeof(one));
        std::shared_ptr<Buffer> output;
        check(predictor.predict(*input, output) == EF_OK, "predict failed");
        check(output != nullptr && output->size() == sizeof(float),
              "adapter output missing or wrong size");
        float result = 0.0f;
        std::memcpy(&result, output->data(), sizeof(result));
        check(result == 3.0f, "adapter output value wrong");
        check(adapter->execute_calls == 1, "execute was not called exactly once");

        // --- 3. load failure: a throwing factory reaches the boundary as a status
        engine->register_executor("broken", []() -> std::shared_ptr<ExecutionInterface> {
            throw std::invalid_argument("no model at this path");
        });
        const ef_status_t load_status = error::boundary([&]() -> ef_status_t {
            (void)engine->create_executor("broken");
            return EF_OK;
        });
        check(load_status == EF_INVALID_ARGUMENT,
              "load failure did not map to EF_INVALID_ARGUMENT");
        check(std::string(error::message()) == "no model at this path",
              "load failure message was lost");
        // A rejected load publishes nothing: the next successful lookup is clean.
        check(engine->create_executor("fake") == adapter,
              "a failed load poisoned a later lookup");

        // --- 4. run failure paths: no output is published on any failure -------
        float pair[2] = {1.0f, 2.0f};
        auto pair_input = Buffer::copy_from(pair, sizeof(pair));

        auto null_execution = std::make_shared<MockExecutor>(MockExecutor::Failure::NullOutput);
        Predictor null_predictor(engine, null_execution);
        output = Buffer::allocate(sizeof(float));
        check(null_predictor.predict(*pair_input, output) == EF_RUNTIME_ERROR,
              "null output did not report EF_RUNTIME_ERROR");
        check(output == nullptr, "null-output failure published a buffer");

        auto short_execution = std::make_shared<MockExecutor>(MockExecutor::Failure::ShortOutput);
        Predictor short_predictor(engine, short_execution);
        output = Buffer::allocate(sizeof(float));
        check(short_predictor.predict(*pair_input, output) == EF_RUNTIME_ERROR,
              "short output did not report EF_RUNTIME_ERROR");
        check(output == nullptr, "short-output failure published a buffer");

        auto throwing_execution =
            std::make_shared<MockExecutor>(MockExecutor::Failure::ThrowOnExecute);
        Predictor throwing_predictor(engine, throwing_execution);
        check(error::boundary([&]() -> ef_status_t {
                  std::shared_ptr<Buffer> ignored;
                  return throwing_predictor.predict(*pair_input, ignored);
              }) == EF_INTERNAL_ERROR,
              "executor exception did not cross the boundary as EF_INTERNAL_ERROR");

        // Wrong-sized input is rejected before the executor runs.
        {
            auto counted = std::make_shared<MockExecutor>();
            Predictor counted_predictor(engine, counted);
            auto tiny = Buffer::allocate(3);
            std::shared_ptr<Buffer> rejected;
            check(counted_predictor.predict(*tiny, rejected) == EF_INVALID_ARGUMENT,
                  "wrong-size input was accepted");
            check(rejected == nullptr, "wrong-size input published an output");
            check(counted->execute_calls() == 0, "executor ran for a rejected input");
        }

        // An unsupported dtype is rejected by metadata validation, never coerced.
        {
            ef_tensor_desc_t descriptor;
            std::memset(&descriptor, 0, sizeof descriptor);
            descriptor.struct_size = sizeof descriptor;
            descriptor.struct_version = EF_TENSOR_DESC_VERSION;
            descriptor.dtype = EF_DTYPE_UNKNOWN;
            descriptor.rank = 1;
            descriptor.shape[0] = 2;
            descriptor.data = pair;
            descriptor.data_size = sizeof pair;
            TensorSpec spec;
            check(validate_tensor_desc(&descriptor, spec) == EF_INVALID_ARGUMENT,
                  "unsupported dtype was accepted");
            check(!is_known_dtype(EF_DTYPE_UNKNOWN),
                  "EF_DTYPE_UNKNOWN was reported as a known dtype");
        }

        // --- 5. repeated close policy: release exactly once, stale never resolves
        check(active_predictor_count() == 0, "predictor registry did not start empty");
        check(active_buffer_count() == 0, "buffer registry did not start empty");
        {
            auto token_predictor = std::make_shared<Predictor>(engine, adapter);
            ef_predictor_t* token = register_predictor(token_predictor);
            check(token != nullptr, "predictor registration failed");
            check(active_predictor_count() == 1, "predictor not active after registration");
            check(acquire_predictor(token) == token_predictor,
                  "registered predictor did not resolve");
            check(release_predictor(token), "first predictor release failed");
            check(!release_predictor(token), "second predictor release succeeded");
            check(acquire_predictor(token) == nullptr,
                  "released predictor token still resolved");
            check(acquire_predictor(nullptr) == nullptr, "null predictor handle resolved");
            check(active_predictor_count() == 0, "predictor still active after release");

            ef_buf_t* buffer_token = register_buffer(Buffer::allocate(8));
            check(buffer_token != nullptr, "buffer registration failed");
            check(active_buffer_count() == 1, "buffer not active after registration");
            check(acquire_buffer(buffer_token) != nullptr, "registered buffer did not resolve");
            check(release_buffer(buffer_token), "first buffer release failed");
            check(!release_buffer(buffer_token), "second buffer release succeeded");
            check(acquire_buffer(buffer_token) == nullptr,
                  "released buffer token still resolved");
            check(acquire_buffer(nullptr) == nullptr, "null buffer handle resolved");
            check(active_buffer_count() == 0, "buffer still active after release");
        }

        // --- 6. output ownership survives the executor and the predictor ------
        std::shared_ptr<Buffer> surviving;
        {
            auto scoped_adapter = std::make_shared<FakeAdapter>();
            auto scoped_engine = std::make_shared<Engine>(make_config());
            Predictor scoped(scoped_engine, scoped_adapter);
            check(scoped.predict(*input, surviving) == EF_OK, "scoped predict failed");
            // Drop the caller's reference to the executor: the predictor keeps it.
            scoped_adapter.reset();
            check(scoped.predict(*input, surviving) == EF_OK,
                  "predict failed after the caller dropped its executor reference");
        }
        check(surviving != nullptr && surviving->size() == sizeof(float),
              "output did not outlive the predictor");
        float survived_value = 0.0f;
        std::memcpy(&survived_value, surviving->data(), sizeof(survived_value));
        check(survived_value == 3.0f, "output bytes changed after predictor destruction");

        const ef_status_t mapped = error::boundary([]() -> ef_status_t {
            throw error::StatusError(EF_NOT_FOUND, "missing model");
        });
        check(mapped == EF_NOT_FOUND, "boundary did not preserve the StatusError status");
        check(std::string(error::message()) == "missing model",
              "boundary did not preserve the StatusError message");

        const ef_status_t cleared = error::boundary([]() -> ef_status_t { return EF_OK; });
        check(cleared == EF_OK, "clean call failed");
        check(error::message()[0] == '\0', "success did not clear the last error");

        std::cout << "Adapter contract test passed: seam, lifecycle, errors, close policy, "
                     "output ownership\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
