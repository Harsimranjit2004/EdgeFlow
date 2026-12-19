// W3-A03..A09 — ExecuTorch adapter unit test: model validation, Program/Method
// load, warm, numerical parity, rebinding, error paths and lifecycle against
// the real TinyCNN fixture.
#include "adapter/executorch/executorch_adapter.h"
#include "error/status_error.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

std::vector<std::uint8_t> read_bytes(const std::string& path, std::size_t expected) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) throw std::runtime_error("cannot open " + path);
    std::vector<std::uint8_t> bytes(expected);
    stream.read(reinterpret_cast<char*>(bytes.data()),
                static_cast<std::streamsize>(expected));
    if (static_cast<std::size_t>(stream.gcount()) != expected) {
        throw std::runtime_error("short read from " + path);
    }
    return bytes;
}

std::vector<float> as_floats(const std::vector<std::uint8_t>& bytes) {
    std::vector<float> values(bytes.size() / sizeof(float));
    std::memcpy(values.data(), bytes.data(), bytes.size());
    return values;
}

void write_bytes(const std::string& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) throw std::runtime_error("cannot create " + path);
    if (!bytes.empty()) {
        stream.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
    }
}

bool within_tolerance(float actual, float expected) {
    const double difference =
        std::fabs(static_cast<double>(actual) - static_cast<double>(expected));
    const double allowed = 1e-5 + 1e-4 * std::fabs(static_cast<double>(expected));
    return difference <= allowed;
}

void check_parity(const edgeflow::Buffer& output,
                  const std::vector<float>& expected,
                  const char* label) {
    check(output.size() == expected.size() * sizeof(float),
          "output byte size does not match expected");
    std::vector<float> actual(expected.size());
    std::memcpy(actual.data(), output.data(), output.size());
    for (std::size_t index = 0; index < expected.size(); ++index) {
        if (!within_tolerance(actual[index], expected[index])) {
            std::cerr << label << " element " << index << ": actual=" << actual[index]
                      << " expected=" << expected[index] << '\n';
            throw std::runtime_error("numerical parity mismatch");
        }
    }
}

struct Failure {
    edgeflow::error::StatusError error;
    std::string message;

    Failure(edgeflow::error::StatusError e) : error(e), message(e.what()) {}
};

template <typename Callable>
Failure expect_status_error(Callable&& callable, const char* what) {
    try {
        callable();
    } catch (const edgeflow::error::StatusError& error) {
        return Failure(error);
    } catch (const std::exception& other) {
        throw std::runtime_error(std::string(what) + ": expected StatusError, got: " +
                                 other.what());
    }
    throw std::runtime_error(std::string(what) + ": call unexpectedly succeeded");
}

}  // namespace

int main(int argc, char** argv) {
    const std::string model_path = argc > 1 ? argv[1] : "models/tinycnn.pte";
    const std::string input_path = argc > 2 ? argv[2] : "models/input.f32";
    const std::string expected_path = argc > 3 ? argv[3] : "models/expected.f32";

    using edgeflow::Buffer;
    using edgeflow::adapter::executorch::ExecuTorchAdapter;

    try {
        const std::vector<std::uint8_t> model_bytes = read_bytes(model_path, 26024);
        const std::vector<std::uint8_t> input_bytes = read_bytes(input_path, 12288);
        const std::vector<float> expected = as_floats(read_bytes(expected_path, 40));

        // --- valid model: spec is derived from metadata ----------------------
        {
            ExecuTorchAdapter adapter(model_path);
            const edgeflow::TensorSpec& input_spec = adapter.input_spec();
            const edgeflow::TensorSpec& output_spec = adapter.output_spec();
            check(input_spec.dtype == EF_DTYPE_FLOAT32, "input dtype");
            check(input_spec.rank == 4, "input rank");
            check(input_spec.shape[0] == 1 && input_spec.shape[1] == 3 &&
                      input_spec.shape[2] == 32 && input_spec.shape[3] == 32,
                  "input shape");
            check(input_spec.element_count == 3072, "input element count");
            check(input_spec.byte_count == 12288, "input byte count");
            check(output_spec.dtype == EF_DTYPE_FLOAT32, "output dtype");
            check(output_spec.rank == 2, "output rank");
            check(output_spec.shape[0] == 1 && output_spec.shape[1] == 10, "output shape");
            check(output_spec.element_count == 10, "output element count");
            check(output_spec.byte_count == 40, "output byte count");

            // warm is idempotent
            adapter.warm();
            adapter.warm();
        }

        // --- argument errors --------------------------------------------------
        {
            Failure failure = expect_status_error(
                [] { ExecuTorchAdapter adapter(""); }, "empty path");
            check(failure.error.status() == EF_INVALID_ARGUMENT, "empty path status");
            check(!failure.message.empty(), "empty path message");

            Failure method_failure = expect_status_error(
                [&] { ExecuTorchAdapter adapter(model_path, ""); }, "empty method");
            check(method_failure.error.status() == EF_INVALID_ARGUMENT,
                  "empty method status");
        }

        // --- missing model file ------------------------------------------------
        {
            Failure failure = expect_status_error(
                [] { ExecuTorchAdapter adapter("/nonexistent/edgeflow_missing_model.pte"); },
                "missing model");
            check(failure.error.status() == EF_NOT_FOUND, "missing model status");
            check(failure.message.find("edgeflow_missing_model.pte") != std::string::npos,
                  "missing model message does not name the path");
        }

        // --- absent method -----------------------------------------------------
        {
            Failure failure = expect_status_error(
                [&] { ExecuTorchAdapter adapter(model_path, "no_such_method"); },
                "absent method");
            // ExecuTorch reports an unknown method as InvalidArgument, so the
            // mapped status is EF_INVALID_ARGUMENT (ADR-0005).
            check(failure.error.status() == EF_INVALID_ARGUMENT, "absent method status");
            check(!failure.message.empty(), "absent method message");
        }

        // --- empty, truncated, garbage model files -----------------------------
        {
            const std::string empty_path = "edgeflow_a03_empty.pte";
            write_bytes(empty_path, {});
            Failure empty_failure = expect_status_error(
                [&] { ExecuTorchAdapter adapter(empty_path); }, "empty model");
            std::remove(empty_path.c_str());
            check(empty_failure.error.status() != EF_OK, "empty model reported EF_OK");
            check(!empty_failure.message.empty(), "empty model message");

            const std::string truncated_path = "edgeflow_a03_truncated.pte";
            write_bytes(truncated_path,
                        std::vector<std::uint8_t>(model_bytes.begin(), model_bytes.begin() + 64));
            Failure truncated_failure = expect_status_error(
                [&] { ExecuTorchAdapter adapter(truncated_path); }, "truncated model");
            std::remove(truncated_path.c_str());
            check(truncated_failure.error.status() != EF_OK, "truncated model reported EF_OK");
            check(!truncated_failure.message.empty(), "truncated model message");

            const std::string garbage_path = "edgeflow_a03_garbage.pte";
            write_bytes(garbage_path, std::vector<std::uint8_t>(256, 0x5A));
            Failure garbage_failure = expect_status_error(
                [&] { ExecuTorchAdapter adapter(garbage_path); }, "garbage model");
            std::remove(garbage_path.c_str());
            check(garbage_failure.error.status() != EF_OK, "garbage model reported EF_OK");
            check(!garbage_failure.message.empty(), "garbage model message");
        }

        // --- numerical parity, rebinding and output independence --------------
        {
            ExecuTorchAdapter adapter(model_path);
            const auto input_buffer = Buffer::copy_from(input_bytes.data(), input_bytes.size());

            auto first = adapter.execute(*input_buffer);
            check_parity(*first, expected, "first run");

            std::vector<float> second_values = as_floats(input_bytes);
            for (float& value : second_values) value = -value;
            const auto second_buffer =
                Buffer::copy_from(second_values.data(), input_bytes.size());
            auto second = adapter.execute(*second_buffer);
            check(second->size() == 40, "second output size");

            std::vector<std::uint8_t> first_snapshot(first->size());
            std::memcpy(first_snapshot.data(), first->data(), first->size());

            auto first_again = adapter.execute(*input_buffer);
            check(std::memcmp(first_snapshot.data(), first->data(), first->size()) == 0,
                  "first output changed after later executions");
            check(std::memcmp(first_again->data(), first_snapshot.data(),
                              first_snapshot.size()) == 0,
                  "same input did not reproduce the same output");
            check(std::memcmp(second->data(), first_snapshot.data(), first_snapshot.size()) != 0,
                  "a different input produced the same output");

            // wrong-size input is rejected before execution
            Failure wrong_size = expect_status_error(
                [&] { (void)adapter.execute(*Buffer::allocate(12)); }, "wrong-size input");
            check(wrong_size.error.status() == EF_INVALID_ARGUMENT,
                  "wrong-size input status");

            // output survives adapter destruction
            std::shared_ptr<Buffer> survived;
            {
                ExecuTorchAdapter scoped(model_path);
                survived = scoped.execute(*input_buffer);
            }
            check_parity(*survived, expected, "after adapter destruction");
        }

        // --- repeated construct / execute / destroy ----------------------------
        {
            const auto input_buffer = Buffer::copy_from(input_bytes.data(), input_bytes.size());
            for (int cycle = 0; cycle < 100; ++cycle) {
                ExecuTorchAdapter repeated(model_path);
                auto output = repeated.execute(*input_buffer);
                if (cycle == 0 || cycle == 99) {
                    check_parity(*output, expected, "lifecycle cycle");
                }
            }
        }

        std::cout << "ExecuTorch adapter test passed: load, specs, parity, rebind, errors, "
                     "lifecycle (100 cycles)\n";
        return 0;
    } catch (const edgeflow::error::StatusError& error) {
        std::cerr << "FAIL (StatusError " << error.status() << "): " << error.what() << '\n';
        return 1;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
