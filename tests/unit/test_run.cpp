#include "api/handle_registry.h"
#include "engine/engine.h"
#include "execution/execution_dispatcher.h"
#include "fixtures/mock_executor.h"
#include "predictor/predictor.h"
#include "run/run.h"

#include <edgeflow/ef_types.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {

using namespace std::chrono_literals;

void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

edgeflow::EngineConfig make_config() {
    return edgeflow::EngineConfig{4, "run-test-root", 0};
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

std::shared_ptr<edgeflow::Predictor> make_predictor(
    const std::shared_ptr<edgeflow::Engine>& engine,
    const std::shared_ptr<edgeflow::ExecutionInterface>& execution
) {
    return std::make_shared<edgeflow::Predictor>(engine, execution);
}

}  // namespace

int main() {
    using namespace edgeflow;
    using namespace edgeflow::api;
    using edgeflow::testing::BlockingExecutor;
    using edgeflow::testing::MockExecutor;
    using State = Run::State;

    try {
        check(active_run_count() == 0, "run registry did not start empty");

        // ---- state machine -------------------------------------------------
        {
            Run run;
            check(run.type() == HandleType::Run, "wrong handle type");
            check(run.state() == State::Queued, "run did not start queued");
            check(!run.wait_for(0ms), "queued run reported terminal");
            check(run.result() == nullptr, "queued run exposed a result");

            check(!run.complete(Buffer::allocate(4)), "queued run accepted a completion");
            check(run.mark_running(), "queued -> running rejected");
            check(!run.mark_running(), "second queued -> running accepted");
            check(run.state() == State::Running, "run is not running");

            check(!run.complete(nullptr), "null output accepted");
            auto output = Buffer::allocate(4);
            check(run.complete(output), "running -> completed rejected");
            check(run.state() == State::Completed, "run did not complete");
            check(run.wait_for(0ms), "completed run did not report terminal");
            check(run.result() == output, "completed run lost its output");

            // terminal states are immutable
            check(!run.complete(Buffer::allocate(4)), "completed run completed twice");
            check(!run.fail(std::make_exception_ptr(std::runtime_error("late"))),
                  "completed run was overwritten as failed");
            check(!run.request_cancel(), "completed run accepted a cancel request");
            check(run.state() == State::Completed, "terminal state changed");
        }
        {
            // cancellation before the worker claims the task
            Run run;
            check(run.request_cancel(), "queued cancel rejected");
            check(run.state() == State::Cancelled, "queued cancel did not take effect");
            check(!run.mark_running(), "cancelled run was started");
            check(run.wait_for(0ms), "cancelled run did not report terminal");
            check(run.request_cancel(), "cancel was not idempotent");
            check(run.result() == nullptr, "cancelled run exposed a result");
        }
        {
            // cancellation observed before completion wins and discards output
            Run run;
            check(run.mark_running(), "start failed");
            check(run.request_cancel(), "running cancel rejected");
            check(run.state() == State::Running, "running cancel resolved too early");
            check(run.complete(Buffer::allocate(4)), "completion was refused");
            check(run.state() == State::Cancelled, "cancellation lost to completion");
            check(run.result() == nullptr, "cancelled run kept its output");
        }
        {
            Run run;
            check(run.mark_running(), "start failed");
            check(run.fail(std::make_exception_ptr(std::runtime_error("boom"))), "fail rejected");
            check(run.state() == State::Failed, "run did not fail");
            check(run.failure() != nullptr, "failure was not retained");
            check(!run.fail(nullptr), "failed run failed twice");
            check(run.wait_for(0ms), "failed run did not report terminal");
        }
        {
            // concurrent terminal transitions: exactly one winner, consistent state
            for (int iteration = 0; iteration < 200; ++iteration) {
                auto run = std::make_shared<Run>();
                check(run->mark_running(), "stress start failed");
                std::thread completer([run] {
                    (void)run->complete(Buffer::allocate(4));
                });
                std::thread canceller([run] { (void)run->request_cancel(); });
                completer.join();
                canceller.join();

                const auto state = run->state();
                check(state == State::Completed || state == State::Cancelled,
                      "stress produced a non-terminal state");
                const bool has_result = run->result() != nullptr;
                check(has_result == (state == State::Completed),
                      "result visibility disagrees with the terminal state");
            }
        }

        // ---- dispatcher ----------------------------------------------------
        auto engine = std::make_shared<Engine>(make_config());
        auto input = make_input(1.5f, 2.25f);

        {
            auto execution = std::make_shared<MockExecutor>();
            auto predictor = make_predictor(engine, execution);
            ExecutionDispatcher dispatcher(4);

            auto run = std::make_shared<Run>();
            check(dispatcher.submit(run, predictor, input) ==
                      ExecutionDispatcher::SubmitResult::Accepted,
                  "submit rejected");
            check(run->wait_for(5s), "submitted run never finished");
            check(run->state() == State::Completed, "submitted run did not complete");
            check(read_float(*run->result()) == 3.75f, "submitted run produced the wrong value");
            check(execution->execute_calls() == 1, "executor did not run exactly once");
            dispatcher.shutdown_and_join();
        }
        {
            // executor throws -> Failed
            auto execution = std::make_shared<MockExecutor>(MockExecutor::Failure::ThrowOnExecute);
            auto predictor = make_predictor(engine, execution);
            ExecutionDispatcher dispatcher(4);

            auto run = std::make_shared<Run>();
            check(dispatcher.submit(run, predictor, input) ==
                      ExecutionDispatcher::SubmitResult::Accepted, "submit rejected");
            check(run->wait_for(5s), "failed run never finished");
            check(run->state() == State::Failed, "throwing executor did not fail the run");
            check(run->failure() != nullptr, "failure was not retained");
            dispatcher.shutdown_and_join();
        }
        {
            // expected failure (no output) also maps to Failed, with a message
            auto execution = std::make_shared<MockExecutor>(MockExecutor::Failure::NullOutput);
            auto predictor = make_predictor(engine, execution);
            ExecutionDispatcher dispatcher(4);

            auto run = std::make_shared<Run>();
            check(dispatcher.submit(run, predictor, input) ==
                      ExecutionDispatcher::SubmitResult::Accepted, "submit rejected");
            check(run->wait_for(5s), "null-output run never finished");
            check(run->state() == State::Failed, "null output did not fail the run");
            dispatcher.shutdown_and_join();
        }
        {
            // bounded queue, and a queued cancel never reaches the predictor
            auto execution = std::make_shared<BlockingExecutor>();
            auto predictor = make_predictor(engine, execution);
            ExecutionDispatcher dispatcher(1);

            auto first = std::make_shared<Run>();
            auto second = std::make_shared<Run>();
            auto third = std::make_shared<Run>();

            check(dispatcher.submit(first, predictor, input) ==
                      ExecutionDispatcher::SubmitResult::Accepted, "first submit rejected");
            check(execution->wait_until_entered(5s), "worker never entered execute");

            check(dispatcher.submit(second, predictor, input) ==
                      ExecutionDispatcher::SubmitResult::Accepted, "second submit rejected");
            check(dispatcher.submit(third, predictor, input) ==
                      ExecutionDispatcher::SubmitResult::Full, "queue capacity was not enforced");

            check(second->request_cancel(), "queued cancel rejected");
            check(second->state() == State::Cancelled, "queued run was not cancelled immediately");

            execution->release();
            check(first->wait_for(5s), "running task did not finish");
            check(first->state() == State::Completed, "running task did not complete");
            check(second->wait_for(5s), "cancelled run never reported terminal");
            check(second->state() == State::Cancelled, "cancelled run changed state");
            check(execution->execute_calls() == 1, "cancelled task still executed");
            dispatcher.shutdown_and_join();
        }
        {
            // handle release during execution must not destroy the run
            auto execution = std::make_shared<BlockingExecutor>();
            auto predictor = make_predictor(engine, execution);
            ExecutionDispatcher dispatcher(2);

            auto run = std::make_shared<Run>();
            ef_run_t* handle = register_run(run);
            check(handle != nullptr, "run registration failed");
            check(dispatcher.submit(run, predictor, input) ==
                      ExecutionDispatcher::SubmitResult::Accepted, "submit rejected");
            check(execution->wait_until_entered(5s), "worker never entered execute");

            check(release_run(handle), "run release failed");
            check(!acquire_run(handle), "released run handle still resolved");

            execution->release();
            check(run->wait_for(5s), "run did not finish after its handle was released");
            check(run->state() == State::Completed, "run did not complete after release");
            dispatcher.shutdown_and_join();
        }

        // ---- registry ------------------------------------------------------
        {
            auto execution = std::make_shared<MockExecutor>();
            auto predictor = make_predictor(engine, execution);
            ef_predictor_t* predictor_handle = register_predictor(predictor);
            check(predictor_handle != nullptr, "predictor registration failed");

            auto run = std::make_shared<Run>();
            ef_run_t* handle = register_run(run);
            check(handle != nullptr, "run registration failed");
            check(active_run_count() == 1, "run was not counted");
            check(acquire_run(handle) == run, "acquire returned the wrong run");
            check(!acquire_run(nullptr), "null run handle was acquired");
            check(!acquire_run(reinterpret_cast<ef_run_t*>(predictor_handle)),
                  "predictor handle was accepted as a run handle");
            check(!acquire_run(reinterpret_cast<ef_run_t*>(uintptr_t{0x12345})),
                  "forged run handle was acquired");

            check(release_run(handle), "run release failed");
            check(active_run_count() == 0, "released run is still counted");
            check(!release_run(handle), "double release succeeded");
            check(!acquire_run(handle), "stale run handle was acquired");
            check(release_predictor(predictor_handle), "predictor release failed");
        }

        std::cout << "Run tests passed: state machine, dispatcher, registry, races\n";
    } catch (const std::exception& error) {
        std::cerr << "Run test failed: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
