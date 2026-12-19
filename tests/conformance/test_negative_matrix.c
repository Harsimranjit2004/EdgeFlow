/* A12 — the negative matrix.
 *
 * Every exported function is called with a null pointer, a forged handle and a
 * handle of the wrong type, and must report the documented status without
 * crashing. This is the test that makes the status contract falsifiable: if a
 * function starts dereferencing a caller-supplied pointer, this binary dies.
 */
#include <edgeflow/edgeflow.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern int ef_test_install_mock_executor(ef_engine_t* engine);

#define FORGED_ENGINE ((ef_engine_t*)(uintptr_t)0x12345)
#define FORGED_PREDICTOR ((ef_predictor_t*)(uintptr_t)0x12345)
#define FORGED_RUN ((ef_run_t*)(uintptr_t)0x12345)
#define FORGED_BUF ((ef_buf_t*)(uintptr_t)0x12345)

static int failures = 0;

static void expect(
    ef_status_t actual,
    ef_status_t expected,
    int line,
    const char* expression
) {
    if (actual != expected) {
        fprintf(stderr, "FAIL line %d: %s returned %d, expected %d (last error: \"%s\")\n",
                line, expression, (int)actual, (int)expected, ef_last_error_message());
        ++failures;
        return;
    }
    /* A rejected call must explain itself. */
    if (expected != EF_OK && ef_last_error_message()[0] == '\0') {
        fprintf(stderr, "FAIL line %d: %s failed without setting an error message\n",
                line, expression);
        ++failures;
    }
}

#define EXPECT(expr, expected) expect((expr), (expected), __LINE__, #expr)

static ef_tensor_desc_t make_descriptor(float* values, size_t count) {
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
    /* ---- version surface ------------------------------------------------ */
    if (ef_abi_version() != EF_ABI_VERSION) {
        fprintf(stderr, "FAIL: ef_abi_version disagrees with EF_ABI_VERSION\n");
        return 1;
    }

    /* ---- engine --------------------------------------------------------- */
    ef_engine_t* engine = NULL;
    EXPECT(ef_engine_create(NULL, &engine), EF_INVALID_ARGUMENT);
    EXPECT(ef_engine_create(NULL, NULL), EF_INVALID_ARGUMENT);

    ef_engine_config_t config = {
        sizeof(ef_engine_config_t), EF_ENGINE_CONFIG_VERSION, 2, "./models", 0
    };
    ef_engine_config_t future = config;
    future.struct_version = 99u;
    ef_engine_t* rejected = (ef_engine_t*)(uintptr_t)1;
    EXPECT(ef_engine_create(&future, &rejected), EF_NOT_SUPPORTED);
    if (rejected != NULL) {
        fprintf(stderr, "FAIL: a rejected create published a handle\n");
        return 2;
    }

    ef_engine_config_t tiny = config;
    tiny.struct_size = 4u;
    EXPECT(ef_engine_create(&tiny, NULL), EF_INVALID_ARGUMENT);

    EXPECT(ef_engine_create(&config, &engine), EF_OK);
    ef_engine_destroy((ef_engine_t*)(uintptr_t)0x12345);
    ef_engine_destroy(NULL);
    /* `engine` stays alive: the predictor fixtures below need it. */

    /* ---- buffer --------------------------------------------------------- */
    float values[2] = {1.5f, 2.25f};
    ef_tensor_desc_t input = make_descriptor(values, 2);
    const void* data = NULL;
    size_t size = 0;
    ef_buf_t* buffer = NULL;

    EXPECT(ef_buf_create(NULL, sizeof values, &buffer), EF_INVALID_ARGUMENT);
    EXPECT(ef_buf_create(values, 0, &buffer), EF_INVALID_ARGUMENT);
    EXPECT(ef_buf_create(values, sizeof values, NULL), EF_INVALID_ARGUMENT);
    EXPECT(ef_buf_data(NULL, &data, &size), EF_INVALID_HANDLE);
    EXPECT(ef_buf_data(FORGED_BUF, &data, &size), EF_INVALID_HANDLE);
    EXPECT(ef_buf_data(buffer, &data, &size), EF_INVALID_HANDLE);
    ef_buf_release(NULL);
    ef_buf_release(FORGED_BUF);

    /* ---- predictor ------------------------------------------------------ */
    ef_predictor_t* predictor = NULL;
    ef_tensor_desc_t spec;
    memset(&spec, 0, sizeof spec);
    spec.struct_size = sizeof spec;
    spec.struct_version = EF_TENSOR_DESC_VERSION;

    EXPECT(ef_predictor_create(NULL, "mock", &predictor), EF_INVALID_HANDLE);
    EXPECT(ef_predictor_create(engine, NULL, &predictor), EF_INVALID_ARGUMENT);
    EXPECT(ef_predictor_create(engine, "", &predictor), EF_INVALID_ARGUMENT);
    EXPECT(ef_predictor_create(FORGED_ENGINE, "mock", &predictor), EF_INVALID_HANDLE);
    EXPECT(ef_predictor_create(engine, "unknown-model", &predictor), EF_NOT_FOUND);

    if (ef_test_install_mock_executor(engine) != 0) {
        fprintf(stderr, "FAIL: fixture executor installation failed\n");
        return 3;
    }
    EXPECT(ef_predictor_create(engine, "mock", &predictor), EF_OK);

    EXPECT(ef_predictor_warm(NULL), EF_INVALID_HANDLE);
    EXPECT(ef_predictor_warm(FORGED_PREDICTOR), EF_INVALID_HANDLE);
    EXPECT(ef_predictor_input_spec(NULL, &spec), EF_INVALID_HANDLE);
    EXPECT(ef_predictor_input_spec(predictor, NULL), EF_INVALID_ARGUMENT);
    EXPECT(ef_predictor_output_spec(NULL, &spec), EF_INVALID_HANDLE);
    EXPECT(ef_predictor_output_spec(predictor, NULL), EF_INVALID_ARGUMENT);

    ef_tensor_desc_t bad_version = spec;
    bad_version.struct_version = 99u;
    EXPECT(ef_predictor_input_spec(predictor, &bad_version), EF_NOT_SUPPORTED);

    ef_buf_t* output = NULL;
    EXPECT(ef_predictor_predict(NULL, &input, &output), EF_INVALID_HANDLE);
    EXPECT(ef_predictor_predict(predictor, NULL, &output), EF_INVALID_ARGUMENT);
    EXPECT(ef_predictor_predict(predictor, &input, NULL), EF_INVALID_ARGUMENT);
    EXPECT(ef_predictor_predict(FORGED_PREDICTOR, &input, &output), EF_INVALID_HANDLE);

    ef_run_t* run = NULL;
    EXPECT(ef_predictor_submit(NULL, &input, &run), EF_INVALID_HANDLE);
    EXPECT(ef_predictor_submit(predictor, NULL, &run), EF_INVALID_ARGUMENT);
    EXPECT(ef_predictor_submit(predictor, &input, NULL), EF_INVALID_ARGUMENT);
    EXPECT(ef_predictor_submit(FORGED_PREDICTOR, &input, &run), EF_INVALID_HANDLE);

    /* ---- run ------------------------------------------------------------ */
    ef_run_state_t state = EF_RUN_QUEUED;
    EXPECT(ef_run_poll(NULL, &state), EF_INVALID_HANDLE);
    EXPECT(ef_run_poll(FORGED_RUN, &state), EF_INVALID_HANDLE);
    EXPECT(ef_run_poll(run, NULL), EF_INVALID_ARGUMENT);
    EXPECT(ef_run_wait(NULL, 0), EF_INVALID_HANDLE);
    EXPECT(ef_run_wait(FORGED_RUN, 0), EF_INVALID_HANDLE);
    EXPECT(ef_run_cancel(NULL), EF_INVALID_HANDLE);
    EXPECT(ef_run_cancel(FORGED_RUN), EF_INVALID_HANDLE);
    EXPECT(ef_run_result(NULL, &output), EF_INVALID_HANDLE);
    EXPECT(ef_run_result(FORGED_RUN, &output), EF_INVALID_HANDLE);
    EXPECT(ef_run_result(run, NULL), EF_INVALID_ARGUMENT);
    ef_run_release(NULL);
    ef_run_release(FORGED_RUN);

    /* ---- wrong handle types --------------------------------------------- */
    /* Each public handle type must be rejected by every other type's verb. */
    EXPECT(ef_predictor_warm((ef_predictor_t*)(void*)engine), EF_INVALID_HANDLE);
    EXPECT(ef_run_poll((ef_run_t*)(void*)engine, &state), EF_INVALID_HANDLE);
    EXPECT(ef_buf_data((const ef_buf_t*)(const void*)engine, &data, &size), EF_INVALID_HANDLE);
    EXPECT(ef_run_poll((ef_run_t*)(void*)predictor, &state), EF_INVALID_HANDLE);
    EXPECT(ef_predictor_warm((ef_predictor_t*)(void*)predictor), EF_OK);
    EXPECT(ef_buf_data((const ef_buf_t*)(const void*)predictor, &data, &size), EF_INVALID_HANDLE);

    /* ---- a valid path still works after all of that ---------------------- */
    EXPECT(ef_predictor_predict(predictor, &input, &output), EF_OK);
    if (output == NULL) {
        fprintf(stderr, "FAIL: successful predict published no buffer\n");
        return 4;
    }
    EXPECT(ef_buf_data(output, &data, &size), EF_OK);
    if (size != sizeof(float)) {
        fprintf(stderr, "FAIL: unexpected output size\n");
        return 5;
    }
    ef_buf_release(output);

    EXPECT(ef_predictor_submit(predictor, &input, &run), EF_OK);
    EXPECT(ef_run_wait(run, 5000), EF_OK);
    EXPECT(ef_run_result(run, &output), EF_OK);
    ef_buf_release(output);
    ef_run_release(run);

    /* ---- release the fixtures in order ---------------------------------- */
    ef_predictor_destroy(NULL);
    ef_predictor_destroy(FORGED_PREDICTOR);
    ef_predictor_destroy(predictor);
    ef_engine_destroy(engine);

    if (failures != 0) {
        fprintf(stderr, "%d negative-matrix expectation(s) failed\n", failures);
        return 6;
    }

    printf("Negative matrix passed: null, forged and wrong-type handles across every export\n");
    return 0;
}
