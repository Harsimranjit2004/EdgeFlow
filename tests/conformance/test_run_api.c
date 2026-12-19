/* A10 conformance: asynchronous submission from a pure C11 consumer.
 * This file never includes a C++ header. */
#include <edgeflow/edgeflow.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Implemented in tests/fixtures/predictor_test_support.cpp. */
extern int ef_test_install_mock_executor(ef_engine_t* engine);

static int fail(int code, const char* what) {
    fprintf(stderr, "FAIL %d: %s (last error: \"%s\")\n", code, what, ef_last_error_message());
    return code;
}

static ef_tensor_desc_t input_descriptor(float* values, size_t count) {
    ef_tensor_desc_t descriptor;
    memset(&descriptor, 0, sizeof descriptor);
    descriptor.struct_size = sizeof descriptor;
    descriptor.struct_version = EF_TENSOR_DESC_VERSION;
    descriptor.dtype = EF_DTYPE_FLOAT32;
    descriptor.rank = 1;
    descriptor.shape[0] = (int64_t)count;
    descriptor.data = values;
    descriptor.data_size = count * sizeof(float);
    return descriptor;
}

int main(void) {
    ef_engine_config_t config = {
        sizeof(ef_engine_config_t), EF_ENGINE_CONFIG_VERSION, 4, "./models", 0
    };
    ef_engine_t* engine = NULL;
    if (ef_engine_create(&config, &engine) != EF_OK || engine == NULL)
        return fail(1, "engine creation failed");
    if (ef_test_install_mock_executor(engine) != 0)
        return fail(2, "fixture executor installation failed");

    ef_predictor_t* predictor = NULL;
    if (ef_predictor_create(engine, "mock", &predictor) != EF_OK || predictor == NULL)
        return fail(3, "predictor creation failed");

    float values[2] = {1.5f, 2.25f};
    ef_tensor_desc_t input = input_descriptor(values, 2);

    /* --- submission rejects malformed input and publishes nothing -------- */
    ef_run_t* run = (ef_run_t*)(uintptr_t)1;
    if (ef_predictor_submit(predictor, NULL, &run) != EF_INVALID_ARGUMENT || run != NULL)
        return fail(4, "null input descriptor was accepted");

    run = (ef_run_t*)(uintptr_t)1;
    if (ef_predictor_submit(predictor, &input, NULL) != EF_INVALID_ARGUMENT)
        return fail(5, "null out pointer was accepted");

    run = (ef_run_t*)(uintptr_t)1;
    if (ef_predictor_submit(NULL, &input, &run) != EF_INVALID_HANDLE || run != NULL)
        return fail(6, "null predictor handle was accepted");

    ef_tensor_desc_t wrong_shape = input;
    float three[3] = {1.0f, 2.0f, 3.0f};
    wrong_shape = input_descriptor(three, 3);
    run = (ef_run_t*)(uintptr_t)1;
    if (ef_predictor_submit(predictor, &wrong_shape, &run) != EF_INVALID_ARGUMENT || run != NULL)
        return fail(7, "incompatible input was accepted");

    /* --- successful submission ------------------------------------------ */
    run = NULL;
    if (ef_predictor_submit(predictor, &input, &run) != EF_OK || run == NULL)
        return fail(8, "valid submission failed");

    ef_run_state_t state = (ef_run_state_t)99;
    if (ef_run_poll(run, &state) != EF_OK) return fail(9, "poll failed");
    if (state != EF_RUN_QUEUED && state != EF_RUN_RUNNING && state != EF_RUN_COMPLETED)
        return fail(10, "poll reported an impossible state");

    if (ef_run_wait(run, 5000) != EF_OK) return fail(11, "wait did not report success");

    state = (ef_run_state_t)99;
    if (ef_run_poll(run, &state) != EF_OK) return fail(12, "second poll failed");
    if (state != EF_RUN_COMPLETED) return fail(13, "run is not completed after a successful wait");

    /* --- result ---------------------------------------------------------- */
    ef_buf_t* first = NULL;
    if (ef_run_result(run, &first) != EF_OK || first == NULL)
        return fail(14, "result retrieval failed");

    const void* bytes = NULL;
    size_t size = 0;
    if (ef_buf_data(first, &bytes, &size) != EF_OK) return fail(15, "result view failed");
    if (bytes == NULL || size != sizeof(float)) return fail(16, "result has the wrong size");
    float sum = 0.0f;
    memcpy(&sum, bytes, sizeof sum);
    if (sum != 3.75f) return fail(17, "result value is wrong");

    /* each call returns an independent handle over the same bytes */
    ef_buf_t* second = NULL;
    if (ef_run_result(run, &second) != EF_OK || second == NULL)
        return fail(18, "second result retrieval failed");
    if (second == first) return fail(19, "result handles were not independent");
    if (ef_buf_data(second, &bytes, &size) != EF_OK || size != sizeof(float))
        return fail(20, "second result view failed");

    ef_buf_release(first);
    sum = 0.0f;
    if (ef_buf_data(second, &bytes, &size) != EF_OK) return fail(21, "second result died with the first");
    memcpy(&sum, bytes, sizeof sum);
    if (sum != 3.75f) return fail(22, "second result changed after releasing the first");
    ef_buf_release(second);

    /* --- terminal behaviour ---------------------------------------------- */
    if (ef_run_cancel(run) != EF_INVALID_STATE)
        return fail(23, "cancelling a completed run was accepted");

    /* --- handle misuse ---------------------------------------------------- */
    if (ef_run_poll(NULL, &state) != EF_INVALID_HANDLE)
        return fail(24, "null run handle was accepted by poll");
    if (ef_run_poll(run, NULL) != EF_INVALID_ARGUMENT)
        return fail(25, "null out state was accepted");
    if (ef_run_poll((ef_run_t*)(void*)engine, &state) != EF_INVALID_HANDLE)
        return fail(26, "engine handle was accepted as a run handle");
    if (ef_run_poll((ef_run_t*)(uintptr_t)0x12345, &state) != EF_INVALID_HANDLE)
        return fail(27, "forged run handle was accepted");
    if (ef_run_wait((ef_run_t*)(uintptr_t)0x12345, 10) != EF_INVALID_HANDLE)
        return fail(28, "forged run handle was accepted by wait");
    if (ef_run_cancel(NULL) != EF_INVALID_HANDLE)
        return fail(29, "null run handle was accepted by cancel");
    if (ef_run_result(run, NULL) != EF_INVALID_ARGUMENT)
        return fail(30, "null out buffer was accepted");

    ef_run_release(run);
    if (ef_last_error_message()[0] != '\0')
        return fail(31, "successful release left an error message");

    ef_run_release(run);
    if (ef_last_error_message()[0] == '\0')
        return fail(32, "double release did not report an error");

    ef_run_release(NULL);
    if (ef_last_error_message()[0] != '\0')
        return fail(33, "null release was not a clean no-op");

    state = (ef_run_state_t)99;
    if (ef_run_poll(run, &state) != EF_INVALID_HANDLE)
        return fail(34, "stale run handle still resolved");

    /* --- releasing a handle never waits for the worker -------------------- */
    ef_run_t* released_early = NULL;
    if (ef_predictor_submit(predictor, &input, &released_early) != EF_OK || released_early == NULL)
        return fail(35, "submission for early release failed");
    ef_run_release(released_early);

    ef_run_t* after_release = NULL;
    if (ef_predictor_submit(predictor, &input, &after_release) != EF_OK || after_release == NULL)
        return fail(36, "submission after an early release failed");
    if (ef_run_wait(after_release, 5000) != EF_OK)
        return fail(37, "run submitted after an early release did not finish");
    ef_run_release(after_release);

    /* --- wait timeout leaves the run alone -------------------------------- */
    /* The fixture executor is instant, so a timeout cannot be forced from C
     * without a blocking executor; the unit test owns that case. */

    ef_predictor_destroy(predictor);
    ef_engine_destroy(engine);

    printf("Run ABI conformance passed: submit/poll/wait/result/cancel/release\n");
    return 0;
}
