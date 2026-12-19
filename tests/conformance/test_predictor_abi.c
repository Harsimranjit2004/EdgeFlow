/* A09 conformance: the synchronous Predictor contract from a pure C11 consumer.
 * This file never includes a C++ header. */
#include <edgeflow/edgeflow.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Implemented in tests/fixtures/predictor_test_support.cpp. Registers a fixture
 * executor so a C caller can exercise the predictor path without a real model.
 * This is test support, not part of the product ABI. */
extern int ef_test_install_mock_executor(ef_engine_t* engine);

static int fail(int code, const char* what) {
    fprintf(stderr, "FAIL %d: %s (last error: \"%s\")\n", code, what, ef_last_error_message());
    return code;
}

static ef_tensor_desc_t empty_descriptor(void) {
    ef_tensor_desc_t descriptor;
    memset(&descriptor, 0, sizeof descriptor);
    descriptor.struct_size = sizeof descriptor;
    descriptor.struct_version = EF_TENSOR_DESC_VERSION;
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

    /* --- creation rejects malformed input and publishes nothing --------- */
    ef_predictor_t* predictor = (ef_predictor_t*)(uintptr_t)1;
    if (ef_predictor_create(engine, NULL, &predictor) != EF_INVALID_ARGUMENT || predictor != NULL)
        return fail(3, "null model name was accepted");

    predictor = (ef_predictor_t*)(uintptr_t)1;
    if (ef_predictor_create(engine, "", &predictor) != EF_INVALID_ARGUMENT || predictor != NULL)
        return fail(4, "empty model name was accepted");

    predictor = (ef_predictor_t*)(uintptr_t)1;
    if (ef_predictor_create(engine, "mock", NULL) != EF_INVALID_ARGUMENT)
        return fail(5, "null out pointer was accepted");

    predictor = (ef_predictor_t*)(uintptr_t)1;
    if (ef_predictor_create(NULL, "mock", &predictor) != EF_INVALID_HANDLE || predictor != NULL)
        return fail(6, "null engine handle was accepted");

    predictor = (ef_predictor_t*)(uintptr_t)1;
    if (ef_predictor_create(engine, "unknown-model", &predictor) != EF_NOT_FOUND || predictor != NULL)
        return fail(7, "unknown model name was not reported as EF_NOT_FOUND");

    if (ef_predictor_create(engine, "mock", &predictor) != EF_OK || predictor == NULL)
        return fail(8, "valid creation failed");

    /* --- the contract is queryable before any prediction ---------------- */
    ef_tensor_desc_t input_spec = empty_descriptor();
    if (ef_predictor_input_spec(predictor, &input_spec) != EF_OK)
        return fail(9, "input spec query failed");
    if (input_spec.dtype != EF_DTYPE_FLOAT32 || input_spec.rank != 1 ||
        input_spec.shape[0] != 2 || input_spec.data_size != 8)
        return fail(10, "input spec reported the wrong contract");
    if (input_spec.data != NULL)
        return fail(11, "input spec exposed a data pointer");

    ef_tensor_desc_t output_spec = empty_descriptor();
    if (ef_predictor_output_spec(predictor, &output_spec) != EF_OK)
        return fail(12, "output spec query failed");
    if (output_spec.dtype != EF_DTYPE_FLOAT32 || output_spec.rank != 1 ||
        output_spec.shape[0] != 1 || output_spec.data_size != 4)
        return fail(13, "output spec reported the wrong contract");

    if (ef_predictor_input_spec(NULL, &input_spec) != EF_INVALID_HANDLE)
        return fail(14, "null predictor handle was accepted by the spec query");

    /* --- warm is idempotent --------------------------------------------- */
    if (ef_predictor_warm(predictor) != EF_OK) return fail(15, "first warm failed");
    if (ef_predictor_warm(predictor) != EF_OK) return fail(16, "second warm failed");

    /* --- synchronous prediction ----------------------------------------- */
    float values[2] = {1.5f, 2.25f};
    ef_tensor_desc_t input = empty_descriptor();
    input.dtype = EF_DTYPE_FLOAT32;
    input.rank = 1;
    input.shape[0] = 2;
    input.data = values;
    input.data_size = sizeof values;

    ef_buf_t* result = (ef_buf_t*)(uintptr_t)1;
    if (ef_predictor_predict(predictor, &input, &result) != EF_OK || result == NULL)
        return fail(17, "prediction failed");

    const void* bytes = NULL;
    size_t size = 0;
    if (ef_buf_data(result, &bytes, &size) != EF_OK) return fail(18, "result view failed");
    if (bytes == NULL || size != sizeof(float)) return fail(19, "result reported the wrong size");

    float sum = 0.0f;
    memcpy(&sum, bytes, sizeof sum);
    if (sum != 3.75f) return fail(20, "result value is wrong");

    /* borrowed input: a second call with the same array must also succeed */
    ef_buf_t* second = NULL;
    if (ef_predictor_predict(predictor, &input, &second) != EF_OK || second == NULL)
        return fail(21, "second prediction failed");
    ef_buf_release(second);

    /* --- failure paths --------------------------------------------------- */
    result = (ef_buf_t*)(uintptr_t)1;
    if (ef_predictor_predict(predictor, NULL, &result) != EF_INVALID_ARGUMENT || result != NULL)
        return fail(22, "null input descriptor was accepted");

    result = (ef_buf_t*)(uintptr_t)1;
    if (ef_predictor_predict(predictor, &input, NULL) != EF_INVALID_ARGUMENT)
        return fail(23, "null out buffer pointer was accepted");

    ef_tensor_desc_t wrong_shape = input;
    wrong_shape.shape[0] = 3;
    wrong_shape.data_size = 3 * sizeof(float);
    float three[3] = {1.0f, 2.0f, 3.0f};
    wrong_shape.data = three;
    result = (ef_buf_t*)(uintptr_t)1;
    if (ef_predictor_predict(predictor, &wrong_shape, &result) != EF_INVALID_ARGUMENT || result != NULL)
        return fail(24, "incompatible input shape was accepted");

    ef_tensor_desc_t wrong_dtype = input;
    wrong_dtype.dtype = EF_DTYPE_INT32;
    result = (ef_buf_t*)(uintptr_t)1;
    if (ef_predictor_predict(predictor, &wrong_dtype, &result) != EF_INVALID_ARGUMENT || result != NULL)
        return fail(25, "incompatible input dtype was accepted");

    result = (ef_buf_t*)(uintptr_t)1;
    if (ef_predictor_predict((ef_predictor_t*)(void*)engine, &input, &result) != EF_INVALID_HANDLE)
        return fail(26, "engine handle was accepted as a predictor handle");

    /* --- handle lifecycle ------------------------------------------------ */
    ef_predictor_destroy(predictor);
    if (ef_last_error_message()[0] != '\0')
        return fail(27, "successful destroy left an error message");

    ef_predictor_destroy(predictor);
    if (ef_last_error_message()[0] == '\0')
        return fail(28, "double destroy did not report an error");

    ef_predictor_destroy(NULL);
    if (ef_last_error_message()[0] != '\0')
        return fail(29, "null destroy was not a clean no-op");

    if (ef_predictor_warm(predictor) != EF_INVALID_HANDLE)
        return fail(30, "stale predictor handle still resolved");

    /* --- the predictor outlives the public engine handle ----------------- */
    ef_predictor_t* survivor = NULL;
    if (ef_predictor_create(engine, "mock", &survivor) != EF_OK || survivor == NULL)
        return fail(31, "second predictor creation failed");

    ef_engine_destroy(engine);

    ef_buf_t* survivor_output = NULL;
    if (ef_predictor_predict(survivor, &input, &survivor_output) != EF_OK || survivor_output == NULL)
        return fail(32, "predictor did not survive release of the engine handle");
    ef_buf_release(survivor_output);
    ef_predictor_destroy(survivor);

    printf("Predictor ABI conformance passed: create/spec/warm/predict/release\n");
    return 0;
}
