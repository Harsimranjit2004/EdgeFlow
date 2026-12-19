/* W3-A09 conformance: a real ExecuTorch model through the public C ABI.
 *
 * Pure C11: includes only EdgeFlow public headers. The ExecuTorch adapter is
 * reached through the built-in .pte-path resolver installed by the test support
 * translation unit, exactly as an embedder would install it. */
#include <edgeflow/edgeflow.h>

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int ef_test_install_executorch_resolver(void);
extern int ef_test_clear_executorch_resolver(void);

static int fail(int code, const char* what) {
    fprintf(stderr, "FAIL %d: %s (last error: \"%s\")\n", code, what, ef_last_error_message());
    return code;
}

static unsigned char* read_file(const char* path, size_t expected) {
    FILE* file = fopen(path, "rb");
    if (file == NULL) return NULL;
    unsigned char* data = (unsigned char*)malloc(expected);
    if (data == NULL) {
        fclose(file);
        return NULL;
    }
    const size_t got = fread(data, 1, expected, file);
    fclose(file);
    if (got != expected) {
        free(data);
        return NULL;
    }
    return data;
}

static int compare_output(const float* actual, const float* expected, size_t count) {
    for (size_t index = 0; index < count; ++index) {
        const double difference = fabs((double)actual[index] - (double)expected[index]);
        const double allowed = 1e-5 + 1e-4 * fabs((double)expected[index]);
        if (difference > allowed) return 0;
    }
    return 1;
}

int main(int argc, char** argv) {
    if (argc < 5) {
        fprintf(stderr, "usage: %s <model.pte> <input.f32> <expected.f32> <corrupt.pte>\n", argv[0]);
        return 2;
    }
    const char* model_path = argv[1];
    const char* input_path = argv[2];
    const char* expected_path = argv[3];
    const char* corrupt_path = argv[4];

    const size_t input_bytes = (size_t)(1 * 3 * 32 * 32) * sizeof(float);
    const size_t output_elements = 10;
    const size_t output_bytes = output_elements * sizeof(float);

    unsigned char* input_data = read_file(input_path, input_bytes);
    if (input_data == NULL) return fail(1, "cannot read input fixture");
    unsigned char* expected_raw = read_file(expected_path, output_bytes);
    if (expected_raw == NULL) {
        free(input_data);
        return fail(2, "cannot read expected fixture");
    }
    const float* expected = (const float*)expected_raw;

    if (ef_test_install_executorch_resolver() != 0) return fail(3, "install resolver failed");

    ef_engine_config_t config = {
        sizeof(ef_engine_config_t), EF_ENGINE_CONFIG_VERSION, 2, "./models", 0
    };
    ef_engine_t* engine = NULL;
    if (ef_engine_create(&config, &engine) != EF_OK || engine == NULL)
        return fail(4, "engine create failed");

    /* --- predictor by model path ----------------------------------------- */
    ef_predictor_t* predictor = NULL;
    if (ef_predictor_create(engine, model_path, &predictor) != EF_OK || predictor == NULL)
        return fail(5, "predictor create for real model failed");

    ef_tensor_desc_t spec;
    memset(&spec, 0, sizeof spec);
    spec.struct_size = sizeof spec;
    spec.struct_version = EF_TENSOR_DESC_VERSION;
    if (ef_predictor_input_spec(predictor, &spec) != EF_OK)
        return fail(6, "input spec failed");
    if (spec.dtype != EF_DTYPE_FLOAT32 || spec.rank != 4 ||
        spec.shape[0] != 1 || spec.shape[1] != 3 || spec.shape[2] != 32 || spec.shape[3] != 32 ||
        spec.data_size != input_bytes || spec.data != NULL)
        return fail(7, "input spec does not describe the model contract");

    memset(&spec, 0, sizeof spec);
    spec.struct_size = sizeof spec;
    spec.struct_version = EF_TENSOR_DESC_VERSION;
    if (ef_predictor_output_spec(predictor, &spec) != EF_OK)
        return fail(8, "output spec failed");
    if (spec.dtype != EF_DTYPE_FLOAT32 || spec.rank != 2 ||
        spec.shape[0] != 1 || spec.shape[1] != 10 ||
        spec.data_size != output_bytes || spec.data != NULL)
        return fail(9, "output spec does not describe the model contract");

    /* --- synchronous predict --------------------------------------------- */
    ef_tensor_desc_t input;
    memset(&input, 0, sizeof input);
    input.struct_size = sizeof input;
    input.struct_version = EF_TENSOR_DESC_VERSION;
    input.dtype = EF_DTYPE_FLOAT32;
    input.rank = 4;
    input.shape[0] = 1;
    input.shape[1] = 3;
    input.shape[2] = 32;
    input.shape[3] = 32;
    input.data = input_data;
    input.data_size = input_bytes;

    ef_buf_t* output = NULL;
    if (ef_predictor_predict(predictor, &input, &output) != EF_OK || output == NULL)
        return fail(10, "real-model predict failed");

    const void* output_view = NULL;
    size_t output_size = 0;
    if (ef_buf_data(output, &output_view, &output_size) != EF_OK)
        return fail(11, "buffer view failed");
    if (output_size != output_bytes)
        return fail(12, "output buffer size is wrong");
    if (!compare_output((const float*)output_view, expected, output_elements))
        return fail(13, "output did not match the reference within tolerance");

    /* --- the same input reproduces the same output ------------------------ */
    ef_buf_t* output_again = NULL;
    if (ef_predictor_predict(predictor, &input, &output_again) != EF_OK)
        return fail(14, "second predict failed");
    const void* second_view = NULL;
    size_t second_size = 0;
    if (ef_buf_data(output_again, &second_view, &second_size) != EF_OK)
        return fail(15, "second buffer view failed");
    if (second_size != output_bytes ||
        memcmp(second_view, output_view, output_bytes) != 0 ||
        !compare_output((const float*)second_view, expected, output_elements))
        return fail(16, "repeated predict changed the output");

    /* --- asynchronous path through the same real adapter ------------------ */
    ef_run_t* run = NULL;
    if (ef_predictor_submit(predictor, &input, &run) != EF_OK || run == NULL)
        return fail(17, "submit failed");
    if (ef_run_wait(run, 30000) != EF_OK)
        return fail(18, "run wait did not complete successfully");
    ef_buf_t* run_output = NULL;
    if (ef_run_result(run, &run_output) != EF_OK || run_output == NULL)
        return fail(19, "run result failed");
    const void* run_view = NULL;
    size_t run_size = 0;
    if (ef_buf_data(run_output, &run_view, &run_size) != EF_OK || run_size != output_bytes)
        return fail(20, "run output view failed");
    if (!compare_output((const float*)run_view, expected, output_elements))
        return fail(21, "asynchronous output did not match the reference");
    ef_buf_release(run_output);
    ef_run_release(run);
    ef_buf_release(output_again);
    ef_buf_release(output);

    /* --- unknown names and corrupt models fail cleanly -------------------- */
    ef_predictor_t* rejected = NULL;
    if (ef_predictor_create(engine, "/nonexistent/edgeflow_missing_model.pte", &rejected) != EF_NOT_FOUND)
        return fail(22, "missing model path did not report EF_NOT_FOUND");
    if (rejected != NULL)
        return fail(23, "a rejected predictor was published");

    FILE* corrupt = fopen(corrupt_path, "wb");
    if (corrupt == NULL) return fail(24, "cannot create corrupt fixture");
    {
        unsigned char garbage[256];
        memset(garbage, 0x5A, sizeof garbage);
        if (fwrite(garbage, 1, sizeof garbage, corrupt) != sizeof garbage) {
            fclose(corrupt);
            return fail(25, "cannot write corrupt fixture");
        }
    }
    fclose(corrupt);
    rejected = NULL;
    const ef_status_t corrupt_status = ef_predictor_create(engine, corrupt_path, &rejected);
    remove(corrupt_path);
    if (corrupt_status == EF_OK || rejected != NULL)
        return fail(26, "a corrupt model was accepted");
    if (ef_last_error_message()[0] == '\0')
        return fail(27, "corrupt model failure carried no message");

    ef_predictor_destroy(predictor);
    ef_engine_destroy(engine);
    if (ef_test_clear_executorch_resolver() != 0) return fail(28, "clear resolver failed");
    free(expected_raw);
    free(input_data);

    printf("Predictor ExecuTorch ABI conformance passed: real model predict + submit\n");
    return 0;
}
