#include <edgeflow/edgeflow.h>

#include "api/handle_registry.h"
#include "buffer/buffer.h"
#include "error/error.h"
#include "error/exception_boundary.h"
#include "execution/execution_dispatcher.h"
#include "predictor/predictor.h"
#include "run/run.h"
#include "tensor/tensor_spec.h"
#include "tensor/tensor_validation.h"

#include <chrono>
#include <cstdint>
#include <exception>
#include <memory>
#include <utility>

namespace {

ef_run_state_t to_public_state(edgeflow::Run::State state) {
    switch (state) {
        case edgeflow::Run::State::Queued:    return EF_RUN_QUEUED;
        case edgeflow::Run::State::Running:   return EF_RUN_RUNNING;
        case edgeflow::Run::State::Completed: return EF_RUN_COMPLETED;
        case edgeflow::Run::State::Failed:    return EF_RUN_FAILED;
        case edgeflow::Run::State::Cancelled: return EF_RUN_CANCELLED;
    }
    return EF_RUN_FAILED;
}

// The status a blocking caller should see for a terminal run, keeping the
// execution failure's message when the executor gave one.
ef_status_t terminal_status(const edgeflow::Run& run) {
    switch (run.state()) {
        case edgeflow::Run::State::Completed:
            return EF_OK;

        case edgeflow::Run::State::Cancelled:
            return edgeflow::error::set(EF_CANCELLED, "Run was cancelled");

        case edgeflow::Run::State::Failed: {
            const auto failure = run.failure();
            if (failure) {
                try {
                    std::rethrow_exception(failure);
                } catch (const std::exception& ex) {
                    return edgeflow::error::set(EF_RUNTIME_ERROR, ex.what());
                } catch (...) {
                    // fall through to the generic message
                }
            }
            return edgeflow::error::set(EF_RUNTIME_ERROR, "Run failed");
        }

        default:
            return edgeflow::error::set(EF_INVALID_STATE, "Run is not terminal");
    }
}

}  // namespace

extern "C" EF_API ef_status_t ef_predictor_submit(
    ef_predictor_t* predictor,
    const ef_tensor_desc_t* input,
    ef_run_t** out_run
) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_run == nullptr) {
            return edgeflow::error::set(
                EF_INVALID_ARGUMENT, "Output run pointer is null");
        }
        *out_run = nullptr;

        if (input == nullptr) {
            return edgeflow::error::set(
                EF_INVALID_ARGUMENT, "Input tensor descriptor is null");
        }
        if (predictor == nullptr) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Predictor handle is null");
        }

        auto object = edgeflow::api::acquire_predictor(predictor);
        if (!object) {
            return edgeflow::error::set(
                EF_INVALID_HANDLE, "Invalid or released predictor handle");
        }

        edgeflow::TensorSpec parsed;
        const ef_status_t validation = edgeflow::validate_tensor_desc(input, parsed);
        if (validation != EF_OK) return validation;

        if (!edgeflow::tensor_specs_match(object->input_spec(), parsed)) {
            return edgeflow::error::set(
                EF_INVALID_ARGUMENT,
                "Input tensor does not match the predictor input contract");
        }

        // Borrowed in, owned before returning: the task must not reference the
        // caller's memory after this function ends.
        auto input_copy = edgeflow::Buffer::copy_from(input->data, parsed.byte_count);

        auto run = std::make_shared<edgeflow::Run>();
        ef_run_t* handle = edgeflow::api::register_run(run);
        if (handle == nullptr) {
            return edgeflow::error::set(
                EF_INTERNAL_ERROR, "Run registration failed");
        }

        const auto submitted = object->engine().dispatcher().submit(
            std::move(run), object, std::move(input_copy));

        switch (submitted) {
            case edgeflow::ExecutionDispatcher::SubmitResult::Accepted:
                break;
            case edgeflow::ExecutionDispatcher::SubmitResult::Full:
                (void)edgeflow::api::release_run(handle);
                return edgeflow::error::set(
                    EF_RESOURCE_EXHAUSTED, "Submission queue is full");
            case edgeflow::ExecutionDispatcher::SubmitResult::Stopping:
            case edgeflow::ExecutionDispatcher::SubmitResult::Invalid:
                // Never publish a handle for work that was not accepted.
                (void)edgeflow::api::release_run(handle);
                return edgeflow::error::set(
                    EF_INVALID_STATE, "Engine is shutting down");
        }

        *out_run = handle;
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_run_poll(
    ef_run_t* run,
    ef_run_state_t* out_state
) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_state == nullptr) {
            return edgeflow::error::set(
                EF_INVALID_ARGUMENT, "Output state pointer is null");
        }
        *out_state = EF_RUN_QUEUED;

        auto object = edgeflow::api::acquire_run(run);
        if (!object) {
            return edgeflow::error::set(
                EF_INVALID_HANDLE, "Invalid or released run handle");
        }

        *out_state = to_public_state(object->state());
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_run_wait(
    ef_run_t* run,
    uint32_t timeout_ms
) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        auto object = edgeflow::api::acquire_run(run);
        if (!object) {
            return edgeflow::error::set(
                EF_INVALID_HANDLE, "Invalid or released run handle");
        }

        // A wait timeout is the caller's decision, not the run's outcome: the
        // state is left untouched and the run keeps executing.
        if (!object->wait_for(std::chrono::milliseconds(timeout_ms))) {
            return edgeflow::error::set(
                EF_TIMEOUT, "Run did not reach a terminal state before the timeout");
        }

        return terminal_status(*object);
    });
}

extern "C" EF_API ef_status_t ef_run_cancel(ef_run_t* run) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        auto object = edgeflow::api::acquire_run(run);
        if (!object) {
            return edgeflow::error::set(
                EF_INVALID_HANDLE, "Invalid or released run handle");
        }

        // Request only: a prediction already running finishes and its output is
        // discarded by the worker.
        if (!object->request_cancel()) {
            return edgeflow::error::set(
                EF_INVALID_STATE, "Run already reached a terminal state");
        }
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_run_result(
    ef_run_t* run,
    ef_buf_t** out_buffer
) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_buffer == nullptr) {
            return edgeflow::error::set(
                EF_INVALID_ARGUMENT, "Output buffer pointer is null");
        }
        *out_buffer = nullptr;

        auto object = edgeflow::api::acquire_run(run);
        if (!object) {
            return edgeflow::error::set(
                EF_INVALID_HANDLE, "Invalid or released run handle");
        }

        switch (object->state()) {
            case edgeflow::Run::State::Queued:
            case edgeflow::Run::State::Running:
                return edgeflow::error::set(
                    EF_INVALID_STATE, "Run has not completed");
            case edgeflow::Run::State::Cancelled:
                return edgeflow::error::set(EF_CANCELLED, "Run was cancelled");
            case edgeflow::Run::State::Failed:
                return terminal_status(*object);
            case edgeflow::Run::State::Completed:
                break;
        }

        auto buffer = object->result();
        if (!buffer) {
            return edgeflow::error::set(
                EF_INTERNAL_ERROR, "Completed run has no output");
        }

        // A fresh token per call; each one independently retains the immutable
        // output bytes and must be released with ef_buf_release.
        ef_buf_t* handle = edgeflow::api::register_buffer(std::move(buffer));
        if (handle == nullptr) {
            return edgeflow::error::set(
                EF_INTERNAL_ERROR, "Output buffer registration failed");
        }

        *out_buffer = handle;
        return EF_OK;
    });
}

extern "C" EF_API void ef_run_release(ef_run_t* run) {
    (void)edgeflow::error::boundary([&]() -> ef_status_t {
        if (run == nullptr) return EF_OK;
        if (!edgeflow::api::release_run(run)) {
            return edgeflow::error::set(
                EF_INVALID_HANDLE, "Invalid or released run handle");
        }
        return EF_OK;
    });
}
