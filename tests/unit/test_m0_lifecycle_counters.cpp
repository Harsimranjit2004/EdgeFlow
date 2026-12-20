// W8-A02 — repeated-lifecycle handle/resource counters through the real model.
//
// The public-path client (test_m0_e2e_client.c) is public-headers-only and can
// report behaviour but not registry state. This unit test drives the same real
// ExecuTorch model through the public C ABI and reads the core's private handle
// registry counters before and after each cycle, so "no unbounded handle
// growth" rests on counted live handles rather than RSS. Retired tokens are
// retained until registry destruction by design; their byte growth is recorded.
#include <edgeflow/edgeflow.h>

#include "api/handle_registry.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

extern "C" int ef_test_install_executorch_resolver(void);
extern "C" int ef_test_clear_executorch_resolver(void);

namespace api = edgeflow::api;

namespace {

constexpr double kAtol = 1e-5;
constexpr double kRtol = 1e-4;
constexpr int kCycles = 100;

void check(bool condition, const std::string& what) {
    if (!condition) throw std::runtime_error(what);
}

std::vector<unsigned char> read_file(const char* path, size_t expected) {
    FILE* file = std::fopen(path, "rb");
    if (file == nullptr) throw std::runtime_error(std::string("cannot open ") + path);
    std::vector<unsigned char> data(expected);
    const size_t got = std::fread(data.data(), 1, expected, file);
    std::fclose(file);
    if (got != expected) throw std::runtime_error(std::string("short read ") + path);
    return data;
}

struct Counters {
    size_t engines;
    size_t predictors;
    size_t buffers;
    size_t runs;
};

Counters active_counters() {
    return Counters{api::active_engine_count(), api::active_predictor_count(),
                    api::active_buffer_count(), api::active_run_count()};
}

struct RetiredBytes {
    size_t engines;
    size_t predictors;
    size_t buffers;
    size_t runs;
};

RetiredBytes retired_bytes() {
    return RetiredBytes{api::retained_engine_token_bytes(), api::retained_predictor_token_bytes(),
                        api::retained_buffer_token_bytes(), api::retained_run_token_bytes()};
}

ef_tensor_desc_t make_input(const std::vector<unsigned char>& bytes) {
    ef_tensor_desc_t input;
    std::memset(&input, 0, sizeof input);
    input.struct_size = sizeof input;
    input.struct_version = EF_TENSOR_DESC_VERSION;
    input.dtype = EF_DTYPE_FLOAT32;
    input.rank = 4;
    input.shape[0] = 1;
    input.shape[1] = 3;
    input.shape[2] = 32;
    input.shape[3] = 32;
    input.data = const_cast<unsigned char*>(bytes.data());
    input.data_size = bytes.size();
    return input;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        if (argc < 4) {
            std::fprintf(stderr, "usage: %s <model.pte> <expected.f32> <input.f32>\n", argv[0]);
            return 2;
        }
        const char* model_path = argv[1];
        const size_t input_bytes = static_cast<size_t>(1 * 3 * 32 * 32) * sizeof(float);
        const size_t output_bytes = 10 * sizeof(float);
        const auto input = read_file(argv[3], input_bytes);
        const auto expected_raw = read_file(argv[2], output_bytes);
        float expected[10];
        std::memcpy(expected, expected_raw.data(), output_bytes);

        if (ef_test_install_executorch_resolver() != 0) throw std::runtime_error("resolver install failed");

        ef_tensor_desc_t desc = make_input(input);
        ef_engine_config_t config = {sizeof(ef_engine_config_t), EF_ENGINE_CONFIG_VERSION, 2,
                                     "./models", 0};

        const Counters baseline = active_counters();
        check(baseline.engines == 0 && baseline.predictors == 0 && baseline.buffers == 0 &&
                  baseline.runs == 0,
              "baseline active counters are not zero");
        const RetiredBytes retired_before = retired_bytes();

        double worst_error = 0.0;
        const auto started = std::chrono::steady_clock::now();
        for (int index = 0; index < kCycles; ++index) {
            ef_engine_t* engine = nullptr;
            check(ef_engine_create(&config, &engine) == EF_OK && engine != nullptr,
                  "cycle engine create failed");
            ef_predictor_t* predictor = nullptr;
            check(ef_predictor_create(engine, model_path, &predictor) == EF_OK && predictor != nullptr,
                  "cycle predictor create failed");
            ef_buf_t* output = nullptr;
            check(ef_predictor_predict(predictor, &desc, &output) == EF_OK && output != nullptr,
                  "cycle predict failed");
            const void* view = nullptr;
            size_t size = 0;
            check(ef_buf_data(output, &view, &size) == EF_OK && size == output_bytes,
                  "cycle output view failed");
            const float* actual = static_cast<const float*>(view);
            for (size_t element = 0; element < 10; ++element) {
                const double reference = static_cast<double>(expected[element]);
                const double diff = std::fabs(static_cast<double>(actual[element]) - reference);
                if (diff > worst_error) worst_error = diff;
                check(diff <= kAtol + kRtol * std::fabs(reference),
                      "cycle output outside golden tolerance");
            }
            ef_buf_release(output);
            ef_predictor_destroy(predictor);
            ef_engine_destroy(engine);

            const Counters after = active_counters();
            if (after.engines != baseline.engines || after.predictors != baseline.predictors ||
                after.buffers != baseline.buffers || after.runs != baseline.runs) {
                throw std::runtime_error("active handle count drifted after cycle " +
                                         std::to_string(index));
            }
        }
        const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                    std::chrono::steady_clock::now() - started)
                                    .count();

        /* Failed predictor creation must not leave a handle behind. */
        ef_engine_t* engine = nullptr;
        check(ef_engine_create(&config, &engine) == EF_OK && engine != nullptr, "engine create");
        ef_predictor_t* rejected = nullptr;
        check(ef_predictor_create(engine, "/nonexistent/edgeflow_missing_model.pte", &rejected) ==
                  EF_NOT_FOUND,
              "missing model expected NOT_FOUND");
        check(rejected == nullptr, "failed predictor create published a handle");
        const Counters after_failure = active_counters();
        check(after_failure.engines == 1 && after_failure.predictors == baseline.predictors &&
                  after_failure.buffers == baseline.buffers && after_failure.runs == baseline.runs,
              "failed predictor created leaked a handle");
        ef_engine_destroy(engine);
        check(active_counters().engines == 0, "engine did not return to baseline after destroy");

        const RetiredBytes retired_after = retired_bytes();
        check(ef_test_clear_executorch_resolver() == 0, "resolver clear failed");

        std::cout << "M0 lifecycle counters OK: " << kCycles
                  << " cycles, active handles returned to baseline each cycle, worst error "
                  << worst_error << ", elapsed_ms=" << elapsed_ms
                  << ", retired_token_bytes_delta(engine)="
                  << (retired_after.engines - retired_before.engines)
                  << " (predictor)=" << (retired_after.predictors - retired_before.predictors)
                  << " (buffer)=" << (retired_after.buffers - retired_before.buffers)
                  << " (run)=" << (retired_after.runs - retired_before.runs) << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
