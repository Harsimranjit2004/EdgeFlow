/* W8-A02 — M0 host end-to-end gate client.
 *
 * A minimal application client: includes only EdgeFlow public headers (C11),
 * reaches the real model through the real ExecuTorch adapter installed as a
 * model-path resolver (the same way an embedder installs it), and prints a
 * machine-readable evidence packet for scripts/run_m0_host_e2e.py.
 *
 * Covers: specs, cold predict + golden comparison (all 10 elements, atol 1e-5 /
 * rtol 1e-4), warm inference timing, asynchronous submit/wait/result, malformed
 * input, missing model, corrupt model, and N repeated create/load/invoke/
 * release/close cycles.
 */
#include <edgeflow/edgeflow.h>

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

extern int ef_test_install_executorch_resolver(void);
extern int ef_test_clear_executorch_resolver(void);

#define M0_ATOL 1e-5
#define M0_RTOL 1e-4
#define WARM_RUNS 5

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}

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

static size_t file_size(const char* path) {
    FILE* file = fopen(path, "rb");
    if (file == NULL) return 0;
    fseek(file, 0, SEEK_END);
    const long size = ftell(file);
    fclose(file);
    return size > 0 ? (size_t)size : 0;
}

static int compare_output(const float* actual, const float* expected, size_t count, double* max_error) {
    int all_ok = 1;
    double worst = 0.0;
    for (size_t index = 0; index < count; ++index) {
        const double reference = (double)expected[index];
        const double diff = fabs((double)actual[index] - reference);
        const double allowed = M0_ATOL + M0_RTOL * fabs(reference);
        if (diff > worst) worst = diff;
        if (diff > allowed) all_ok = 0;
    }
    *max_error = worst;
    return all_ok;
}

static ef_tensor_desc_t make_input(const unsigned char* input_data, size_t input_bytes) {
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
    input.data = (void*)input_data;
    input.data_size = input_bytes;
    return input;
}

int main(int argc, char** argv) {
    if (argc < 6) {
        fprintf(stderr, "usage: %s <model.pte> <input.f32> <expected.f32> <corrupt.pte> <cycles>\n", argv[0]);
        return 2;
    }
    const char* model_path = argv[1];
    const char* input_path = argv[2];
    const char* expected_path = argv[3];
    const char* corrupt_path = argv[4];
    const int cycles = atoi(argv[5]);
    if (cycles <= 0) {
        fprintf(stderr, "cycles must be positive\n");
        return 2;
    }

    const size_t input_bytes = (size_t)(1 * 3 * 32 * 32) * sizeof(float);
    const size_t output_elements = 10;
    const size_t output_bytes = output_elements * sizeof(float);
    const size_t model_bytes = file_size(model_path);

    unsigned char* input_data = read_file(input_path, input_bytes);
    if (input_data == NULL) return fail(1, "cannot read input fixture");
    unsigned char* expected_raw = read_file(expected_path, output_bytes);
    if (expected_raw == NULL) {
        free(input_data);
        return fail(2, "cannot read expected fixture");
    }
    const float* expected = (const float*)expected_raw;

    if (ef_test_install_executorch_resolver() != 0) return fail(3, "install resolver failed");

    /* --- engine + cold model load --------------------------------------- */
    ef_engine_config_t config = {
        sizeof(ef_engine_config_t), EF_ENGINE_CONFIG_VERSION, 2, "./models", 0
    };
    ef_engine_t* engine = NULL;
    const double t_engine_0 = now_ms();
    if (ef_engine_create(&config, &engine) != EF_OK || engine == NULL)
        return fail(4, "engine create failed");
    const double t_engine_1 = now_ms();

    ef_predictor_t* predictor = NULL;
    const double t_load_0 = now_ms();
    if (ef_predictor_create(engine, model_path, &predictor) != EF_OK || predictor == NULL)
        return fail(5, "predictor create for real model failed");
    const double t_load_1 = now_ms();

    /* --- specs ----------------------------------------------------------- */
    ef_tensor_desc_t spec;
    memset(&spec, 0, sizeof spec);
    spec.struct_size = sizeof spec;
    spec.struct_version = EF_TENSOR_DESC_VERSION;
    if (ef_predictor_input_spec(predictor, &spec) != EF_OK)
        return fail(6, "input spec failed");
    if (spec.dtype != EF_DTYPE_FLOAT32 || spec.rank != 4 || spec.shape[0] != 1 ||
        spec.shape[1] != 3 || spec.shape[2] != 32 || spec.shape[3] != 32 ||
        spec.data_size != input_bytes || spec.data != NULL)
        return fail(7, "input spec does not describe [1,3,32,32] float32");
    memset(&spec, 0, sizeof spec);
    spec.struct_size = sizeof spec;
    spec.struct_version = EF_TENSOR_DESC_VERSION;
    if (ef_predictor_output_spec(predictor, &spec) != EF_OK)
        return fail(8, "output spec failed");
    if (spec.dtype != EF_DTYPE_FLOAT32 || spec.rank != 2 || spec.shape[0] != 1 ||
        spec.shape[1] != 10 || spec.data_size != output_bytes || spec.data != NULL)
        return fail(9, "output spec does not describe [1,10] float32");

    ef_tensor_desc_t input = make_input(input_data, input_bytes);

    /* --- cold inference + golden comparison ------------------------------ */
    ef_buf_t* output = NULL;
    const double t_cold_0 = now_ms();
    if (ef_predictor_predict(predictor, &input, &output) != EF_OK || output == NULL)
        return fail(10, "cold predict failed");
    const double t_cold_1 = now_ms();
    const void* view = NULL;
    size_t view_size = 0;
    if (ef_buf_data(output, &view, &view_size) != EF_OK || view_size != output_bytes)
        return fail(11, "output view is wrong");
    double max_error = 0.0;
    if (!compare_output((const float*)view, expected, output_elements, &max_error)) {
        ef_buf_release(output);
        return fail(12, "cold output did not match the golden vector within tolerance");
    }
    ef_buf_release(output);

    /* --- warm inference --------------------------------------------------- */
    double warm_total_ms = 0.0;
    for (int index = 0; index < WARM_RUNS; ++index) {
        ef_buf_t* warm_output = NULL;
        const double t_warm_0 = now_ms();
        if (ef_predictor_predict(predictor, &input, &warm_output) != EF_OK || warm_output == NULL)
            return fail(13, "warm predict failed");
        const double t_warm_1 = now_ms();
        warm_total_ms += (t_warm_1 - t_warm_0);
        const void* warm_view = NULL;
        size_t warm_size = 0;
        double warm_error = 0.0;
        if (ef_buf_data(warm_output, &warm_view, &warm_size) != EF_OK || warm_size != output_bytes ||
            !compare_output((const float*)warm_view, expected, output_elements, &warm_error)) {
            ef_buf_release(warm_output);
            return fail(14, "warm output did not match the golden vector");
        }
        if (warm_error > max_error) max_error = warm_error;
        ef_buf_release(warm_output);
    }

    /* --- asynchronous path ------------------------------------------------- */
    ef_run_t* run = NULL;
    if (ef_predictor_submit(predictor, &input, &run) != EF_OK || run == NULL)
        return fail(15, "submit failed");
    if (ef_run_wait(run, 30000) != EF_OK) return fail(16, "run wait failed");
    ef_buf_t* run_output = NULL;
    if (ef_run_result(run, &run_output) != EF_OK || run_output == NULL)
        return fail(17, "run result failed");
    const void* run_view = NULL;
    size_t run_size = 0;
    double run_error = 0.0;
    if (ef_buf_data(run_output, &run_view, &run_size) != EF_OK || run_size != output_bytes ||
        !compare_output((const float*)run_view, expected, output_elements, &run_error))
        return fail(18, "async output did not match the golden vector");
    if (run_error > max_error) max_error = run_error;
    ef_buf_release(run_output);
    ef_run_release(run);

    /* --- structured error paths -------------------------------------------- */
    ef_tensor_desc_t bad = input;
    bad.data_size = sizeof(float);  /* contract is 12288 bytes */
    ef_buf_t* rejected_output = NULL;
    if (ef_predictor_predict(predictor, &bad, &rejected_output) != EF_INVALID_ARGUMENT)
        return fail(19, "malformed input did not report EF_INVALID_ARGUMENT");
    if (rejected_output != NULL) return fail(20, "malformed input published an output buffer");

    ef_tensor_desc_t bad_rank = input;
    bad_rank.rank = 2;
    bad_rank.shape[0] = 1;
    bad_rank.shape[1] = 10;
    rejected_output = NULL;
    if (ef_predictor_predict(predictor, &bad_rank, &rejected_output) != EF_INVALID_ARGUMENT)
        return fail(21, "wrong-rank input did not report EF_INVALID_ARGUMENT");
    if (rejected_output != NULL) return fail(22, "wrong-rank input published an output buffer");

    ef_predictor_t* rejected = NULL;
    if (ef_predictor_create(engine, "/nonexistent/edgeflow_missing_model.pte", &rejected) != EF_NOT_FOUND)
        return fail(23, "missing model did not report EF_NOT_FOUND");
    if (rejected != NULL) return fail(24, "missing model published a predictor");

    FILE* corrupt = fopen(corrupt_path, "wb");
    if (corrupt == NULL) return fail(25, "cannot create corrupt fixture");
    {
        unsigned char garbage[256];
        memset(garbage, 0x5A, sizeof garbage);
        if (fwrite(garbage, 1, sizeof garbage, corrupt) != sizeof garbage) {
            fclose(corrupt);
            return fail(26, "cannot write corrupt fixture");
        }
    }
    fclose(corrupt);
    rejected = NULL;
    const ef_status_t corrupt_status = ef_predictor_create(engine, corrupt_path, &rejected);
    remove(corrupt_path);
    if (corrupt_status == EF_OK || rejected != NULL)
        return fail(27, "corrupt model was accepted");
    if (ef_last_error_message()[0] == '\0')
        return fail(28, "corrupt model failure carried no message");

    ef_predictor_destroy(predictor);
    ef_engine_destroy(engine);

    /* --- repeated lifecycle ------------------------------------------------ */
    uint64_t loops_ms = (uint64_t)0;
    const double t_loop_0 = now_ms();
    int completed = 0;
    for (int index = 0; index < cycles; ++index) {
        ef_engine_t* cycle_engine = NULL;
        if (ef_engine_create(&config, &cycle_engine) != EF_OK || cycle_engine == NULL)
            return fail(29, "cycle engine create failed");
        ef_predictor_t* cycle_predictor = NULL;
        if (ef_predictor_create(cycle_engine, model_path, &cycle_predictor) != EF_OK ||
            cycle_predictor == NULL)
            return fail(30, "cycle predictor create failed");
        ef_buf_t* cycle_output = NULL;
        if (ef_predictor_predict(cycle_predictor, &input, &cycle_output) != EF_OK ||
            cycle_output == NULL)
            return fail(31, "cycle predict failed");
        const void* cycle_view = NULL;
        size_t cycle_size = 0;
        double cycle_error = 0.0;
        if (ef_buf_data(cycle_output, &cycle_view, &cycle_size) != EF_OK ||
            cycle_size != output_bytes ||
            !compare_output((const float*)cycle_view, expected, output_elements, &cycle_error)) {
            ef_buf_release(cycle_output);
            return fail(32, "cycle output did not match the golden vector");
        }
        ef_buf_release(cycle_output);
        ef_predictor_destroy(cycle_predictor);
        ef_engine_destroy(cycle_engine);
        ++completed;
    }
    const double t_loop_1 = now_ms();
    loops_ms = (uint64_t)(t_loop_1 - t_loop_0);

    if (ef_test_clear_executorch_resolver() != 0) return fail(33, "clear resolver failed");
    free(expected_raw);
    free(input_data);

    printf("METRIC model_bytes=%zu\n", model_bytes);
    printf("METRIC tolerance_atol=%.0e\n", (double)M0_ATOL);
    printf("METRIC tolerance_rtol=%.0e\n", (double)M0_RTOL);
    printf("METRIC max_abs_error=%.9g\n", max_error);
    printf("METRIC output_matches=1\n");
    printf("METRIC engine_create_ms=%.3f\n", t_engine_1 - t_engine_0);
    printf("METRIC cold_model_load_ms=%.3f\n", t_load_1 - t_load_0);
    printf("METRIC cold_inference_ms=%.3f\n", t_cold_1 - t_cold_0);
    printf("METRIC warm_inference_ms_mean=%.3f\n", warm_total_ms / WARM_RUNS);
    printf("METRIC warm_runs=%d\n", WARM_RUNS);
    printf("METRIC lifecycle_cycles=%d\n", cycles);
    printf("METRIC lifecycle_cycles_completed=%d\n", completed);
    printf("METRIC lifecycle_total_ms=%llu\n", (unsigned long long)loops_ms);
    printf("METRIC backend=unknown\n");
    printf("M0 HOST E2E OK\n");
    return 0;
}
