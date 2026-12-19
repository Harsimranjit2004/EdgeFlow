#include "api/handle_registry.h"
#include "engine/engine.h"
#include "error/error.h"
#include "fixtures/mock_executor.h"
#include "predictor/predictor.h"

#include <edgeflow/ef_types.h>

#include <atomic>
#include <cstring>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {

void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

edgeflow::EngineConfig make_config() {
    return edgeflow::EngineConfig{4, "predictor-test-root", 0};
}

std::shared_ptr<edgeflow::Buffer> make_input(float first, float second) {
    float values[2] = {first, second};
    return edgeflow::Buffer::copy_from(values, sizeof(values));
}

float read_float(const edgeflow::Buffer& buffer) {
    float value = 0.0f;
    std::memcpy(&value, buffer.data(), sizeof(float));
    return value;
}

template <typename Callable>
bool throws_invalid_argument(Callable&& callable) {
    try {
        callable();
    } catch (const std::invalid_argument&) {
        return true;
    } catch (...) {
        return false;
    }
    return false;
}

}  // namespace

int main() {
    using namespace edgeflow;
    using namespace edgeflow::api;
    using edgeflow::testing::MockExecutor;

    try {
        check(active_predictor_count() == 0, "predictor registry did not start empty");

        // --- construction ---------------------------------------------------
        auto engine = std::make_shared<Engine>(make_config());
        auto execution = std::make_shared<MockExecutor>();

        check(throws_invalid_argument([&] {
                  Predictor predictor(nullptr, execution);
              }),
              "null engine was accepted");
        check(throws_invalid_argument([&] {
                  Predictor predictor(engine, nullptr);
              }),
              "null execution was accepted");

        Predictor predictor(engine, execution);
        check(predictor.type() == HandleType::Predictor, "wrong handle type");
        check(predictor.input_spec().byte_count == 8, "input contract byte count is wrong");
        check(predictor.input_spec().rank == 1 && predictor.input_spec().shape[0] == 2,
              "input contract shape is wrong");
        check(predictor.output_spec().byte_count == 4, "output contract byte count is wrong");
        check(tensor_specs_match(predictor.input_spec(), execution->input_spec()),
              "predictor did not capture the executor input contract");

        // --- warm -----------------------------------------------------------
        check(predictor.warm() == EF_OK, "first warm failed");
        check(predictor.warm() == EF_OK, "second warm failed");
        check(execution->warm_calls() == 1, "warm was not idempotent");

        {
            auto failing = std::make_shared<MockExecutor>(MockExecutor::Failure::ThrowOnWarm);
            Predictor warm_failure(engine, failing);
            bool propagated = false;
            try {
                (void)warm_failure.warm();
            } catch (const std::runtime_error&) {
                propagated = true;
            }
            check(propagated, "warm failure was swallowed instead of propagated");
        }

        // --- predict --------------------------------------------------------
        auto input = make_input(1.5f, 2.25f);
        std::shared_ptr<Buffer> output;
        check(predictor.predict(*input, output) == EF_OK, "predict failed");
        check(output != nullptr, "predict produced no output");
        check(output->size() == 4, "output has the wrong size");
        check(read_float(*output) == 3.75f, "output value is wrong");
        check(execution->execute_calls() == 1, "executor was not invoked exactly once");

        // predict must not warm a cold predictor behind the caller's back
        {
            auto cold_execution = std::make_shared<MockExecutor>();
            Predictor cold(engine, cold_execution);
            std::shared_ptr<Buffer> cold_output;
            check(cold.predict(*input, cold_output) == EF_OK, "cold predict failed");
            check(cold_execution->warm_calls() == 0, "predict implicitly warmed the executor");
        }

        output.reset();
        check(predictor.predict(*Buffer::allocate(4), output) == EF_INVALID_ARGUMENT,
              "wrong-sized input was accepted");
        check(output == nullptr, "failed predict published an output");
        check(execution->execute_calls() == 1, "failed predict still executed");

        // --- executor misbehaviour -----------------------------------------
        {
            auto null_output = std::make_shared<MockExecutor>(MockExecutor::Failure::NullOutput);
            Predictor bad(engine, null_output);
            std::shared_ptr<Buffer> result;
            check(bad.predict(*input, result) == EF_RUNTIME_ERROR,
                  "null executor output was not rejected");
            check(result == nullptr, "null-output failure published a buffer");
        }
        {
            auto short_output = std::make_shared<MockExecutor>(MockExecutor::Failure::ShortOutput);
            Predictor bad(engine, short_output);
            std::shared_ptr<Buffer> result;
            check(bad.predict(*input, result) == EF_RUNTIME_ERROR,
                  "short executor output was not rejected");
            check(result == nullptr, "short-output failure published a buffer");
        }
        {
            auto throwing = std::make_shared<MockExecutor>(MockExecutor::Failure::ThrowOnExecute);
            Predictor bad(engine, throwing);
            std::shared_ptr<Buffer> result;
            bool propagated = false;
            try {
                (void)bad.predict(*input, result);
            } catch (const std::runtime_error&) {
                propagated = true;
            }
            check(propagated, "executor exception was swallowed");
        }

        // --- registry -------------------------------------------------------
        ef_engine_t* engine_handle = register_engine(std::make_shared<Engine>(make_config()));
        check(engine_handle != nullptr, "engine registration failed");

        auto registered = std::make_shared<Predictor>(engine, std::make_shared<MockExecutor>());
        ef_predictor_t* predictor_handle = register_predictor(registered);
        check(predictor_handle != nullptr, "predictor registration failed");
        check(active_predictor_count() == 1, "predictor was not counted as active");
        check(acquire_predictor(predictor_handle) == registered, "acquire returned the wrong object");
        check(!acquire_predictor(nullptr), "null predictor handle was acquired");
        check(!acquire_predictor(reinterpret_cast<ef_predictor_t*>(engine_handle)),
              "engine handle was accepted as a predictor handle");
        check(!acquire_predictor(reinterpret_cast<ef_predictor_t*>(uintptr_t{0x12345})),
              "forged predictor handle was acquired");

        check(release_predictor(predictor_handle), "predictor release failed");
        check(active_predictor_count() == 0, "released predictor is still counted");
        check(!release_predictor(predictor_handle), "double release succeeded");
        check(!acquire_predictor(predictor_handle), "stale predictor handle was acquired");

        // --- engine lifetime -------------------------------------------------
        Predictor survivor(engine, std::make_shared<MockExecutor>());
        check(release_engine(engine_handle), "engine release failed");
        std::shared_ptr<Buffer> survivor_output;
        check(survivor.predict(*input, survivor_output) == EF_OK,
              "predictor did not survive release of the public engine handle");
        check(read_float(*survivor_output) == 3.75f, "survivor produced the wrong value");

        // --- concurrency -----------------------------------------------------
        {
            auto concurrent_execution = std::make_shared<MockExecutor>();
            auto concurrent = std::make_shared<Predictor>(engine, concurrent_execution);
            std::atomic<int> failures{0};
            std::vector<std::thread> workers;
            for (int thread_index = 0; thread_index < 4; ++thread_index) {
                workers.emplace_back([&failures, concurrent, thread_index] {
                    for (int iteration = 0; iteration < 200; ++iteration) {
                        const float first = static_cast<float>(thread_index + 1);
                        const float second = static_cast<float>(iteration);
                        auto local_input = make_input(first, second);
                        std::shared_ptr<Buffer> local_output;
                        if (concurrent->predict(*local_input, local_output) != EF_OK ||
                            local_output == nullptr ||
                            read_float(*local_output) != first + second) {
                            failures.fetch_add(1, std::memory_order_relaxed);
                        }
                    }
                });
            }
            for (auto& worker : workers) worker.join();
            check(failures.load() == 0, "concurrent predict produced wrong results");
            check(concurrent_execution->execute_calls() == 4 * 200,
                  "concurrent predict did not invoke the executor once per call");
        }

        std::cout << "Predictor tests passed: contract, lifecycle, registry, concurrency\n";
    } catch (const std::exception& error) {
        std::cerr << "Predictor test failed: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
