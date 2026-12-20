// W7-A01 — host boundary contract test (ADR-0011).
//
// Drives the public C ABI exactly the way a mobile facade will: opaque handles
// wrapped and closed once, input copied for the call, output copied out of the
// buffer before release, errors mapped with the message captured immediately,
// stale handles rejected instead of dereferenced. Uses the fixture mock executor
// (no ExecuTorch, no mobile SDK) so the lifecycle contract is proven on host
// before any platform binding exists.
#include <edgeflow/edgeflow.h>

#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>

extern "C" int ef_test_install_mock_executor(ef_engine_t* engine);

namespace {

void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

void expect_status(ef_status_t actual, ef_status_t expected, const char* what) {
    if (actual != expected) {
        std::string message = std::string(what) + ": expected " + ef_status_string(expected) +
                              ", got " + ef_status_string(actual) + " (\"" +
                              ef_last_error_message() + "\")";
        throw std::runtime_error(message);
    }
}

ef_engine_config_t make_config() {
    ef_engine_config_t config;
    std::memset(&config, 0, sizeof config);
    config.struct_size = sizeof config;
    config.struct_version = EF_ENGINE_CONFIG_VERSION;
    config.max_sessions = 4;
    config.storage_root = "mobile-boundary-root";
    return config;
}

ef_tensor_desc_t make_input_desc(float* values) {
    ef_tensor_desc_t desc;
    std::memset(&desc, 0, sizeof desc);
    desc.struct_size = sizeof desc;
    desc.struct_version = EF_TENSOR_DESC_VERSION;
    desc.dtype = EF_DTYPE_FLOAT32;
    desc.rank = 1;
    desc.shape[0] = 2;
    desc.data = values;
    desc.data_size = 2 * sizeof(float);
    return desc;
}

// Facade-style output read: copy the bytes out, then release the buffer once.
float read_output_copy(ef_buf_t* buf, const char* what) {
    const void* view = nullptr;
    size_t size = 0;
    expect_status(ef_buf_data(buf, &view, &size), EF_OK, what);
    if (size != sizeof(float)) throw std::runtime_error(std::string(what) + ": wrong buffer size");
    float value = 0.0f;
    std::memcpy(&value, view, sizeof value);
    ef_buf_release(buf);
    return value;
}

void test_version_and_status_strings() {
    check(ef_abi_version() > 0, "ef_abi_version must be positive");
    check(ef_version() != nullptr && ef_version()[0] != '\0', "ef_version must be non-empty");
    check(ef_status_string(EF_INVALID_ARGUMENT) != nullptr &&
              ef_status_string(EF_INVALID_ARGUMENT)[0] != '\0',
          "ef_status_string(EF_INVALID_ARGUMENT)");
    check(ef_status_string(EF_NOT_FOUND) != nullptr, "ef_status_string(EF_NOT_FOUND)");
}

void test_engine_error_message_and_success_clears() {
    ef_engine_config_t invalid = make_config();
    invalid.max_sessions = 0;
    ef_engine_t* engine = nullptr;
    expect_status(ef_engine_create(&invalid, &engine), EF_INVALID_ARGUMENT, "invalid config");
    check(engine == nullptr, "a rejected engine create published a handle");

    // Facades copy the message immediately on the same thread (ADR-0011 D9).
    const std::string message = ef_last_error_message();
    check(!message.empty(), "error status came without a message");

    const ef_engine_config_t valid = make_config();
    expect_status(ef_engine_create(&valid, &engine), EF_OK, "valid engine create");
    check(engine != nullptr, "valid engine create did not publish a handle");
    check(ef_last_error_message()[0] == '\0', "a successful call must clear the last error");

    ef_engine_destroy(engine);
}

void test_prediction_lifecycle_and_close() {
    const ef_engine_config_t config = make_config();
    ef_engine_t* engine = nullptr;
    expect_status(ef_engine_create(&config, &engine), EF_OK, "engine create");
    check(ef_test_install_mock_executor(engine) == 0, "install mock executor");

    ef_predictor_t* predictor = nullptr;
    expect_status(ef_predictor_create(engine, "mock", &predictor), EF_OK, "predictor create");
    check(predictor != nullptr, "predictor create published no handle");

    // Specs are metadata-only; the facade reads them on any thread.
    ef_tensor_desc_t input_spec;
    std::memset(&input_spec, 0, sizeof input_spec);
    input_spec.struct_size = sizeof input_spec;
    input_spec.struct_version = EF_TENSOR_DESC_VERSION;
    expect_status(ef_predictor_input_spec(predictor, &input_spec), EF_OK, "input spec");
    check(input_spec.dtype == EF_DTYPE_FLOAT32 && input_spec.rank == 1 &&
              input_spec.shape[0] == 2 && input_spec.data_size == 2 * sizeof(float) &&
              input_spec.data == nullptr,
          "input spec does not describe the mock contract");

    ef_tensor_desc_t output_spec;
    std::memset(&output_spec, 0, sizeof output_spec);
    output_spec.struct_size = sizeof output_spec;
    output_spec.struct_version = EF_TENSOR_DESC_VERSION;
    expect_status(ef_predictor_output_spec(predictor, &output_spec), EF_OK, "output spec");
    check(output_spec.dtype == EF_DTYPE_FLOAT32 && output_spec.rank == 1 &&
              output_spec.shape[0] == 1 && output_spec.data_size == sizeof(float),
          "output spec does not describe the mock contract");

    expect_status(ef_predictor_warm(predictor), EF_OK, "warm");
    expect_status(ef_predictor_warm(predictor), EF_OK, "warm is idempotent");

    // Synchronous prediction: input borrowed for the call, output copied out.
    float input_values[2] = {1.5f, 2.25f};
    ef_tensor_desc_t input = make_input_desc(input_values);
    ef_buf_t* output = nullptr;
    expect_status(ef_predictor_predict(predictor, &input, &output), EF_OK, "predict");
    check(output != nullptr, "predict published no output buffer");
    const float first_result = read_output_copy(output, "sync result");
    check(first_result == 3.75f, "mock prediction result mismatch");

    // Invalid input: rejected with a message; no output published.
    float short_values[1] = {1.0f};
    ef_tensor_desc_t wrong = make_input_desc(short_values);
    wrong.data_size = sizeof(float);
    ef_buf_t* rejected = nullptr;
    expect_status(ef_predictor_predict(predictor, &wrong, &rejected), EF_INVALID_ARGUMENT,
                  "wrong-size input");
    check(rejected == nullptr, "a failed predict published an output buffer");
    check(ef_last_error_message()[0] != '\0', "rejected predict came without a message");

    expect_status(ef_predictor_predict(predictor, nullptr, &rejected), EF_INVALID_ARGUMENT,
                  "null input descriptor");

    // Unknown model name and null out-pointer: typed errors, no handle.
    expect_status(ef_predictor_create(engine, "mock", nullptr), EF_INVALID_ARGUMENT,
                  "null out_predictor");
    ef_predictor_t* missing = nullptr;
    expect_status(ef_predictor_create(engine, "no-such-model", &missing), EF_NOT_FOUND,
                  "unknown model name");
    check(missing == nullptr, "unknown model name published a predictor");
    const std::string missing_message = ef_last_error_message();
    check(!missing_message.empty(), "EF_NOT_FOUND carried no message");

    // Async path: submit on the facade, wait on the worker, result copied.
    ef_run_t* run = nullptr;
    expect_status(ef_predictor_submit(predictor, &input, &run), EF_OK, "submit");
    check(run != nullptr, "submit published no run handle");

    ef_run_state_t state = EF_RUN_QUEUED;
    expect_status(ef_run_poll(run, &state), EF_OK, "poll");
    expect_status(ef_run_wait(run, 5000), EF_OK, "wait");

    ef_buf_t* async_output = nullptr;
    expect_status(ef_run_result(run, &async_output), EF_OK, "run result");
    check(async_output != nullptr, "run result published no buffer");
    const float async_result = read_output_copy(async_output, "async result");
    check(async_result == 3.75f, "mock async result mismatch");

    ef_run_release(run);
    // A released run handle is rejected, never dereferenced.
    expect_status(ef_run_poll(run, &state), EF_INVALID_HANDLE, "poll on released run");
    check(ef_last_error_message()[0] != '\0', "stale run handle produced no message");

    // Close the predictor: stale handle rejected; NULL releases clear the error.
    ef_predictor_destroy(predictor);
    expect_status(ef_predictor_warm(predictor), EF_INVALID_HANDLE, "warm on closed predictor");
    ef_predictor_destroy(nullptr);
    ef_run_release(nullptr);
    ef_buf_release(nullptr);
    check(ef_last_error_message()[0] == '\0',
          "NULL destroy/release must be a no-op that clears the last error");
    ef_engine_destroy(nullptr);

    ef_engine_destroy(engine);

    // Copied outputs remain valid after every native handle is gone.
    check(first_result == 3.75f && async_result == 3.75f,
          "copied outputs changed after native teardown");
}

}  // namespace

int main() {
    try {
        test_version_and_status_strings();
        test_engine_error_message_and_success_clears();
        test_prediction_lifecycle_and_close();

        std::cout << "Mobile boundary contract test passed: handles closed once, outputs copied, "
                     "errors mapped, stale handles rejected\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
