/* Face mesh example conformance: a real pretrained MediaPipe Face Mesh model
 * (468 landmarks, exported by scripts/export_facemesh.py) through the public
 * EdgeFlow C ABI and the real ExecuTorch adapter.
 *
 * Pure C11: includes only EdgeFlow public headers.  Contract:
 *   input  [1, 3, 192, 192] float32 RGB in [0, 1]
 *   output [1, 1405] float32 = 468 * (x, y, z) landmarks + face-presence prob
 */
#include <edgeflow/edgeflow.h>

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int ef_test_install_executorch_resolver(void);
extern int ef_test_clear_executorch_resolver(void);

#define FACEMESH_ATOL 1e-3
#define FACEMESH_RTOL 1e-3
#define FACEMESH_LANDMARKS 468
#define FACEMESH_OUTPUT_ELEMENTS (FACEMESH_LANDMARKS * 3 + 1)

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

int main(int argc, char** argv) {
    if (argc < 4) {
        fprintf(stderr, "usage: %s <facemesh.pte> <facemesh_input.f32> <facemesh_expected.f32>\n", argv[0]);
        return 2;
    }
    const size_t input_bytes = (size_t)(1 * 3 * 192 * 192) * sizeof(float);
    const size_t output_bytes = (size_t)FACEMESH_OUTPUT_ELEMENTS * sizeof(float);

    unsigned char* input_data = read_file(argv[2], input_bytes);
    if (input_data == NULL) return fail(1, "cannot read facemesh input fixture");
    unsigned char* expected_raw = read_file(argv[3], output_bytes);
    if (expected_raw == NULL) {
        free(input_data);
        return fail(2, "cannot read facemesh expected fixture");
    }
    const float* expected = (const float*)expected_raw;

    if (ef_test_install_executorch_resolver() != 0) return fail(3, "install resolver failed");

    ef_engine_config_t config = {
        sizeof(ef_engine_config_t), EF_ENGINE_CONFIG_VERSION, 2, "./models", 0
    };
    ef_engine_t* engine = NULL;
    if (ef_engine_create(&config, &engine) != EF_OK || engine == NULL)
        return fail(4, "engine create failed");

    ef_predictor_t* predictor = NULL;
    if (ef_predictor_create(engine, argv[1], &predictor) != EF_OK || predictor == NULL)
        return fail(5, "predictor create for facemesh.pte failed");

    ef_tensor_desc_t spec;
    memset(&spec, 0, sizeof spec);
    spec.struct_size = sizeof spec;
    spec.struct_version = EF_TENSOR_DESC_VERSION;
    if (ef_predictor_input_spec(predictor, &spec) != EF_OK)
        return fail(6, "input spec failed");
    if (spec.dtype != EF_DTYPE_FLOAT32 || spec.rank != 4 || spec.shape[0] != 1 ||
        spec.shape[1] != 3 || spec.shape[2] != 192 || spec.shape[3] != 192 ||
        spec.data_size != input_bytes || spec.data != NULL)
        return fail(7, "input spec does not describe [1,3,192,192] float32");

    memset(&spec, 0, sizeof spec);
    spec.struct_size = sizeof spec;
    spec.struct_version = EF_TENSOR_DESC_VERSION;
    if (ef_predictor_output_spec(predictor, &spec) != EF_OK)
        return fail(8, "output spec failed");
    if (spec.dtype != EF_DTYPE_FLOAT32 || spec.rank != 2 || spec.shape[0] != 1 ||
        spec.shape[1] != FACEMESH_OUTPUT_ELEMENTS || spec.data_size != output_bytes ||
        spec.data != NULL)
        return fail(9, "output spec does not describe [1,1405] float32");

    ef_tensor_desc_t input;
    memset(&input, 0, sizeof input);
    input.struct_size = sizeof input;
    input.struct_version = EF_TENSOR_DESC_VERSION;
    input.dtype = EF_DTYPE_FLOAT32;
    input.rank = 4;
    input.shape[0] = 1;
    input.shape[1] = 3;
    input.shape[2] = 192;
    input.shape[3] = 192;
    input.data = input_data;
    input.data_size = input_bytes;

    ef_buf_t* output = NULL;
    if (ef_predictor_predict(predictor, &input, &output) != EF_OK || output == NULL)
        return fail(10, "facemesh predict failed");
    const void* view = NULL;
    size_t view_size = 0;
    if (ef_buf_data(output, &view, &view_size) != EF_OK || view_size != output_bytes)
        return fail(11, "facemesh output view is wrong");

    const float* actual = (const float*)view;
    double max_error = 0.0;
    size_t mismatches = 0;
    for (size_t index = 0; index < FACEMESH_OUTPUT_ELEMENTS; ++index) {
        const double reference = (double)expected[index];
        const double diff = fabs((double)actual[index] - reference);
        if (diff > max_error) max_error = diff;
        if (diff > (double)FACEMESH_ATOL + (double)FACEMESH_RTOL * fabs(reference)) ++mismatches;
    }
    if (mismatches != 0) {
        ef_buf_release(output);
        return fail(12, "facemesh output did not match the golden vector within tolerance");
    }
    const float presence = actual[FACEMESH_OUTPUT_ELEMENTS - 1];

    /* Second predict on the same input must reproduce the same output. */
    ef_buf_t* second = NULL;
    if (ef_predictor_predict(predictor, &input, &second) != EF_OK || second == NULL)
        return fail(13, "second facemesh predict failed");
    const void* second_view = NULL;
    size_t second_size = 0;
    if (ef_buf_data(second, &second_view, &second_size) != EF_OK || second_size != output_bytes ||
        memcmp(second_view, view, output_bytes) != 0)
        return fail(14, "repeated facemesh predict changed the output");
    ef_buf_release(second);

    /* Malformed input: rejected with a structured error, no output published. */
    ef_tensor_desc_t bad = input;
    bad.data_size = sizeof(float);
    ef_buf_t* rejected = NULL;
    if (ef_predictor_predict(predictor, &bad, &rejected) != EF_INVALID_ARGUMENT)
        return fail(15, "malformed input did not report EF_INVALID_ARGUMENT");
    if (rejected != NULL) return fail(16, "malformed input published an output buffer");

    ef_buf_release(output);
    ef_predictor_destroy(predictor);
    ef_engine_destroy(engine);
    if (ef_test_clear_executorch_resolver() != 0) return fail(17, "clear resolver failed");
    free(expected_raw);
    free(input_data);

    printf("FaceMesh E2E OK: 468 landmarks (1405 floats) matched eager reference, "
           "max_abs_error=%.9g, presence=%.6f, tolerance atol=%.0e rtol=%.0e\n",
           max_error, (double)presence, (double)FACEMESH_ATOL, (double)FACEMESH_RTOL);
    return 0;
}
