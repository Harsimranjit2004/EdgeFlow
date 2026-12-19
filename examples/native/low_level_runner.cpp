
#include <executorch/extension/data_loader/file_data_loader.h>
#include <executorch/runtime/core/data_loader.h>
#include <executorch/runtime/core/exec_aten/exec_aten.h>
#include <executorch/runtime/core/tag.h>
#include <executorch/runtime/platform/runtime.h>
#include <executorch/runtime/executor/program.h>
#include <executorch/runtime/executor/method_meta.h>
#include <executorch/runtime/core/memory_allocator.h>
#include <executorch/runtime/core/span.h>
#include <executorch/runtime/core/hierarchical_allocator.h>
#include <executorch/runtime/executor/memory_manager.h>
#include <executorch/runtime/executor/method.h>
#include "process_memory.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <string>
#include <vector>
#include <memory>
#include <new>
#include <numeric>
#include <optional>

#include <utility>
#include <stdexcept>



using executorch::extension::FileDataLoader;
using executorch::runtime::DataLoader;
using executorch::runtime::Program;
using executorch::runtime::Tag;
using executorch::aten::ScalarType;
using executorch::runtime::MemoryAllocator;
using executorch::runtime::Span;
using executorch::runtime::HierarchicalAllocator;
using executorch::runtime::MemoryManager;
namespace {

struct LatencySummary {
    double min = 0.0;
    double max = 0.0;
    double mean = 0.0;
    double p50 = 0.0;
    double p90 = 0.0;
    double p95 = 0.0;
    double p99 = 0.0;
    double stddev = 0.0;
};

LatencySummary summarize_latencies(std::vector<double> values) {
    LatencySummary result;
    if (values.empty()) return result;
    std::sort(values.begin(), values.end());
    result.min = values.front();
    result.max = values.back();
    result.mean = std::accumulate(values.begin(), values.end(), 0.0) /
        static_cast<double>(values.size());
    double squared_error = 0.0;
    for (const double value : values) {
        const double difference = value - result.mean;
        squared_error += difference * difference;
    }
    result.stddev = std::sqrt(squared_error / static_cast<double>(values.size()));
    const auto percentile = [&values](double fraction) {
        const std::size_t rank = static_cast<std::size_t>(
            std::ceil(fraction * static_cast<double>(values.size())));
        return values[std::max<std::size_t>(1, rank) - 1];
    };
    result.p50 = percentile(0.50);
    result.p90 = percentile(0.90);
    result.p95 = percentile(0.95);
    result.p99 = percentile(0.99);
    return result;
}

void write_latency_json(std::ostream& output, const LatencySummary& summary) {
    output << "{\"min\":" << summary.min << ",\"max\":" << summary.max
           << ",\"mean\":" << summary.mean << ",\"p50\":" << summary.p50
           << ",\"p90\":" << summary.p90 << ",\"p95\":" << summary.p95
           << ",\"p99\":" << summary.p99 << ",\"stddev\":"
           << summary.stddev
           << ",\"percentile_method\":\"nearest-rank; rank=ceil(p*n)\""
           << ",\"p99_caveat\":\"Indicative only for small sample counts; not robust tail-latency evidence\"}";
}

void write_optional_bytes(std::ostream& output,
                          const std::optional<std::uint64_t>& bytes) {
    if (bytes) output << *bytes;
    else output << "null";
}

// ============================================================
// Configuration
// ============================================================

constexpr std::size_t kInputElements = 3072;
constexpr std::size_t kOutputElements = 10;
constexpr std::size_t kBytesToRead = 16;
constexpr std::size_t kTempMemorySize = 1 * 1024 * 1024;
constexpr std::size_t kBufferAlignment =
    alignof(std::max_align_t);

constexpr std::size_t kMethodMemorySize = 4 * 1024 * 1024;
static_assert(kTempMemorySize <= std::numeric_limits<std::uint32_t>::max(),
              "Temporary memory exceeds allocator capacity");

static_assert(
    sizeof(float) == 4 &&
    std::numeric_limits<float>::is_iec559,
    "EdgeFlow requires IEEE 754 Float32"
);

// ============================================================
// Assignment 3: Read binary input
// ============================================================

bool read_input(
    const std::string& path,
    std::vector<float>& output
) {
    constexpr std::size_t expected_bytes =
        kInputElements * sizeof(float);

    std::ifstream file(
        path,
        std::ios::binary | std::ios::ate
    );

    if (!file) {
        std::cerr << "[ERROR] Unable to open input file: "
                  << path << '\n';

        return false;
    }

    const auto file_size = file.tellg();

    if (file_size !=
        static_cast<std::streamoff>(expected_bytes)) {

        std::cerr << "[ERROR] Input file must contain "
                  << expected_bytes << " bytes\n";

        return false;
    }

    file.seekg(0, std::ios::beg);

    if (!file) {
        std::cerr << "[ERROR] Failed to seek input file\n";
        return false;
    }

    output.resize(kInputElements);

    if (!file.read(
            reinterpret_cast<char*>(output.data()),
            static_cast<std::streamsize>(expected_bytes)
        )) {

        std::cerr << "[ERROR] Failed to read input file\n";

        output.clear();
        return false;
    }

    return true;
}

// ============================================================
// Assignment 4: Write binary output
// ============================================================

bool read_expected_output(
    const std::string& path,
    std::vector<float>& output
) {
    constexpr std::size_t expected_bytes = kOutputElements * sizeof(float);
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file || file.tellg() != static_cast<std::streamoff>(expected_bytes)) {
        std::cerr << "[ERROR] Expected output must contain " << expected_bytes
                  << " bytes: " << path << '\n';
        return false;
    }
    file.seekg(0, std::ios::beg);
    output.resize(kOutputElements);
    if (!file.read(reinterpret_cast<char*>(output.data()),
                   static_cast<std::streamsize>(expected_bytes))) {
        std::cerr << "[ERROR] Failed to read expected output: " << path << '\n';
        output.clear();
        return false;
    }
    for (const float value : output) {
        if (!std::isfinite(value)) {
            std::cerr << "[ERROR] Expected output contains a non-finite value\n";
            return false;
        }
    }
    return true;
}

bool write_output(
    const std::string& path,
    const std::vector<float>& values
) {
    if (values.size() != kOutputElements) {
        std::cerr << "[ERROR] Output must contain "
                  << kOutputElements << " values\n";

        return false;
    }

    std::ofstream file(
        path,
        std::ios::binary | std::ios::trunc
    );

    if (!file) {
        std::cerr << "[ERROR] Unable to open output file: "
                  << path << '\n';

        return false;
    }

    const std::size_t byte_count =
        values.size() * sizeof(float);

    file.write(
        reinterpret_cast<const char*>(values.data()),
        static_cast<std::streamsize>(byte_count)
    );

    if (!file) {
        std::cerr << "[ERROR] Failed to write output file\n";
        return false;
    }

    file.close();

    if (!file) {
        std::cerr << "[ERROR] Failed to close output file\n";
        return false;
    }

    return true;
}

// ============================================================
// Assignment 6: Inspect model header
// ============================================================

bool inspect_model_header(
    DataLoader& loader,
    std::size_t model_size
) {
    if (model_size < kBytesToRead) {
        std::cerr << "[ERROR] Model file is too small to read "
                  << kBytesToRead << " bytes\n";

        return false;
    }

    const DataLoader::SegmentInfo program_segment(
        DataLoader::SegmentInfo::Type::Program
    );

    auto bytes_result = loader.load(
        0,
        kBytesToRead,
        program_segment
    );

    if (!bytes_result.ok()) {
        std::cerr << "[ERROR] Failed to read model header"
                  << "; error code: "
                  << static_cast<std::uint32_t>(
                         bytes_result.error()
                     )
                  << '\n';

        return false;
    }

    auto& bytes_buffer = bytes_result.get();

    if (bytes_buffer.size() != kBytesToRead ||
        bytes_buffer.data() == nullptr) {

        std::cerr << "[ERROR] Invalid model header buffer\n";
        return false;
    }

    const auto* bytes =
        static_cast<const std::uint8_t*>(
            bytes_buffer.data()
        );

    std::cout << "[OK] First 16 bytes: ";

    const auto previous_flags = std::cout.flags();
    const auto previous_fill = std::cout.fill();

    for (std::size_t i = 0;
         i < bytes_buffer.size();
         ++i) {

        if (i != 0) {
            std::cout << ' ';
        }

        std::cout << std::hex
                  << std::setw(2)
                  << std::setfill('0')
                  << static_cast<unsigned int>(bytes[i]);
    }

    std::cout.flags(previous_flags);
    std::cout.fill(previous_fill);

    std::cout << '\n';

    // Verify the requested memory alignment.

    const auto address =
        reinterpret_cast<std::uintptr_t>(
            bytes_buffer.data()
        );

    if (address % kBufferAlignment != 0) {
        std::cerr << "[ERROR] Buffer address is not aligned to "
                  << kBufferAlignment << " bytes\n";

        return false;
    }

    std::cout << "[OK] Buffer alignment verified ("
              << kBufferAlignment << " bytes)\n";

    return true;

    // bytes_result and its FreeableBuffer are
    // automatically destroyed when this function exits.
}

// ============================================================
// Assignment 7: Enumerate available methods
// ============================================================

bool validate_forward_method(const Program& program) {

    const std::size_t method_count =
        program.num_methods();

    std::cout << "[OK] Number of methods: "
              << method_count << '\n';

    bool forward_found = false;

    for (std::size_t index = 0;
         index < method_count;
         ++index) {

        auto method_name_result =
            program.get_method_name(index);

        if (!method_name_result.ok()) {
            std::cerr << "[ERROR] Failed to get method name"
                      << " at index " << index
                      << "; error code: "
                      << static_cast<std::uint32_t>(
                             method_name_result.error()
                         )
                      << '\n';

            return false;
        }

        const char* method_name =
            method_name_result.get();

        if (method_name == nullptr) {
            std::cerr << "[ERROR] Invalid method name\n";
            return false;
        }

        std::cout << "[OK] Method[" << index << "]: "
                  << method_name << '\n';

        if (std::strcmp(method_name, "forward") == 0) {
            forward_found = true;
        }
    }

    if (!forward_found) {
        std::cerr << "[ERROR] Program does not contain "
                  << "a forward method\n";

        return false;
    }

    std::cout << "[OK] Forward method found\n";

    return true;
}


// ============================================================
// Assignment 8: Inspect and validate tensor metadata
// ============================================================

template <typename TensorInfo>
bool inspect_tensor_metadata(
    const TensorInfo& info,
    const char* label,
    std::size_t index,
    const std::vector<std::int32_t>& expected_shape,
    std::size_t expected_bytes
) {
    const auto prefix = std::string(label) + "[" +
                        std::to_string(index) + "]";
    const auto fail = [&](const char* message) {
        std::cerr << "[ERROR] " << prefix << ": " << message << '\n';
        return false;
    };
    const auto sizes = info.sizes();
    const std::size_t rank = sizes.size();
    const auto scalar_type = info.scalar_type();
    const auto max_size = std::numeric_limits<std::size_t>::max();

    if (rank != expected_shape.size()) {
        return fail("Unexpected rank");
    }

    std::size_t num_elements = 1;
    for (std::size_t dim = 0; dim < rank; ++dim) {
        if (sizes[dim] <= 0 || sizes[dim] != expected_shape[dim]) {
            return fail("Unsupported tensor shape");
        }
        const auto size = static_cast<std::size_t>(sizes[dim]);
        if (num_elements > max_size / size) {
            return fail("Element count overflow");
        }
        num_elements *= size;
    }

    if (scalar_type != ScalarType::Float) {
        return fail("Expected Float32");
    }
    const std::size_t element_size = executorch::aten::elementSize(scalar_type);
    if (element_size != sizeof(float) || num_elements > max_size / element_size) {
        return fail("Invalid element size or byte count overflow");
    }
    const std::size_t calculated_bytes = num_elements * element_size;
    const std::size_t n_bytes = info.nbytes();
    if (calculated_bytes != n_bytes || n_bytes != expected_bytes) {
        return fail("Tensor byte count mismatch");
    }

    const auto dim_order = info.dim_order();
    if (dim_order.size() != rank) {
        return fail("Dimension order rank mismatch");
    }
    std::vector<bool> seen(rank, false);
    for (std::size_t i = 0; i < rank; ++i) {
        const auto dim = static_cast<std::size_t>(dim_order[i]);
        if (dim >= rank || seen[dim]) {
            return fail("Invalid dimension order");
        }
        seen[dim] = true;
    }

    // Compute dense strides in reverse physical dimension order.
    std::vector<std::size_t> strides(rank);
    std::size_t running_stride = 1;
    for (std::size_t i = rank; i > 0; --i) {
        const auto dim = static_cast<std::size_t>(dim_order[i - 1]);
        const auto size = static_cast<std::size_t>(sizes[dim]);
        strides[dim] = running_stride;
        if (running_stride > max_size / size) {
            return fail("Stride overflow");
        }
        running_stride *= size;
    }
    if (running_stride != num_elements) {
        return fail("Stride product mismatch");
    }
    // The binary fixtures use standard contiguous dimension order.
    for (std::size_t i = 0; i < rank; ++i) {
        if (static_cast<std::size_t>(dim_order[i]) != i) {
            return fail("Unsupported tensor layout");
        }
    }

    const auto print_sequence = [&](const char* name, const auto& values) {
        std::cout << "[OK] " << prefix << ' ' << name << ": [";
        for (std::size_t i = 0; i < values.size(); ++i) {
            if (i != 0) std::cout << ", ";
            std::cout << +values[i];
        }
        std::cout << "]\n";
    };
    std::cout << "[OK] " << prefix << " rank: " << rank << '\n';
    print_sequence("shape", sizes);
    std::cout << "[OK] " << prefix << " elements: " << num_elements << '\n';
    std::cout << "[OK] " << prefix << " dtype: Float32 (ID "
              << static_cast<int>(scalar_type) << ")\n";
    std::cout << "[OK] " << prefix << " element size: " << element_size << " bytes\n";
    std::cout << "[OK] " << prefix << " bytes: " << n_bytes << '\n';
    print_sequence("dimension order", dim_order);
    print_sequence("strides", strides);
    std::cout << "[OK] " << prefix << " memory planned: "
              << (info.is_memory_planned() ? "Yes" : "No") << '\n';
    return true;
}

// Convert a signed or unsigned integral buffer size safely.
template <typename Size>
bool checked_buffer_size(Size raw, std::size_t& size) {
    if constexpr (std::numeric_limits<Size>::is_signed) {
        if (raw < 0) return false;
    }
    if (static_cast<std::uintmax_t>(raw) >
        std::numeric_limits<std::size_t>::max()) {
        return false;
    }
    size = static_cast<std::size_t>(raw);
    return true;
}

} // namespace

// ============================================================
// Main runner
// ============================================================

int main(int argc, char* argv[]) try {

    std::cout << "EdgeFlow Native Runner\n\n";

    // ========================================================
    // Assignment 2: Validate command-line arguments
    // ========================================================

    if (argc < 4) {
        std::cerr << "Usage: " << argv[0]
                  << " <model.pte> <input.f32> <output.f32> [options]\n"
                  << "Options: --benchmark --warmup N --iterations N --json PATH\n"
                  << "         --repeat-input PATH --repeat-output PATH\n"
                  << "         --expected PATH --negative-input-tests --lifecycle-only\n";
        return 1;
    }

    const std::string model_path = argv[1];
    const std::string input_path = argv[2];
    const std::string output_path = argv[3];
    bool benchmark_mode = false;
    bool negative_input_tests = false;
    bool lifecycle_only = false;
    std::size_t warmup_iterations = 10;
    std::size_t measured_iterations = 100;
    std::string json_path;
    std::string repeat_input_path;
    std::string repeat_output_path;
    std::string expected_output_path;

    for (int argument = 4; argument < argc; ++argument) {
        const std::string option = argv[argument];
        if (option == "--benchmark") {
            benchmark_mode = true;
        } else if (option == "--negative-input-tests") {
            negative_input_tests = true;
        } else if (option == "--lifecycle-only") {
            lifecycle_only = true;
        } else if (option == "--warmup" || option == "--iterations" ||
                   option == "--json" || option == "--repeat-input" ||
                   option == "--repeat-output" || option == "--expected") {
            if (argument + 1 >= argc) {
                std::cerr << "[ERROR] Missing value for " << option << '\n';
                return 1;
            }
            const std::string value = argv[++argument];
            if (option == "--json") json_path = value;
            else if (option == "--repeat-input") repeat_input_path = value;
            else if (option == "--repeat-output") repeat_output_path = value;
            else if (option == "--expected") expected_output_path = value;
            else {
                try {
                    std::size_t consumed = 0;
                    const auto parsed = std::stoull(value, &consumed);
                    if (consumed != value.size() ||
                        parsed > std::numeric_limits<std::size_t>::max()) {
                        throw std::invalid_argument("out of range");
                    }
                    if (option == "--warmup") warmup_iterations = parsed;
                    else measured_iterations = parsed;
                    benchmark_mode = true;
                } catch (const std::exception&) {
                    std::cerr << "[ERROR] Invalid iteration count for "
                              << option << ": " << value << '\n';
                    return 1;
                }
            }
        } else {
            std::cerr << "[ERROR] Unknown option: " << option << '\n';
            return 1;
        }
    }
    if ((repeat_input_path.empty()) != (repeat_output_path.empty()) ||
        (benchmark_mode && measured_iterations == 0) ||
        (negative_input_tests && (benchmark_mode || lifecycle_only)) ||
        (negative_input_tests && !repeat_input_path.empty())) {
        std::cerr << "[ERROR] Inconsistent runner options or zero measured iterations\n";
        return 1;
    }
    if (!benchmark_mode) {
        warmup_iterations = 0;
        measured_iterations = 1;
    }

    std::cout << "[OK] Arguments validated\n";

    const auto rss_before_model_load = edgeflow::process_memory::resident_bytes();

    // ========================================================
    // Assignment 5: Initialize ExecuTorch runtime
    // ========================================================

    executorch::runtime::runtime_init();

    std::cout << "[OK] ExecuTorch runtime initialized\n";

    // ========================================================
    // Assignment 3: Load input tensor data
    // ========================================================

    std::vector<float> input;

    if (!read_input(input_path, input)) {
        return 1;
    }

    std::cout << "[OK] Input loaded: "
              << input.size()
              << " elements\n";

    // ========================================================
    // Assignment 6: Create FileDataLoader
    // ========================================================

    const auto model_file_load_start = std::chrono::steady_clock::now();
    auto loader_result = FileDataLoader::from(
        model_path.c_str(),
        kBufferAlignment
    );

    if (!loader_result.ok()) {
        std::cerr << "[ERROR] Failed to create FileDataLoader"
                  << " for " << model_path
                  << "; error code: "
                  << static_cast<std::uint32_t>(
                         loader_result.error()
                     )
                  << '\n';

        return 1;
    }

    auto& loader = loader_result.get();

    std::cout << "[OK] FileDataLoader created\n";

    // ========================================================
    // Assignment 6: Query model size
    // ========================================================

    auto model_size_result = loader.size();

    if (!model_size_result.ok()) {
        std::cerr << "[ERROR] Failed to query model size"
                  << "; error code: "
                  << static_cast<std::uint32_t>(
                         model_size_result.error()
                     )
                  << '\n';

        return 1;
    }

    const std::size_t model_size =
        model_size_result.get();
    const auto model_file_load_end = std::chrono::steady_clock::now();
    const double model_file_load_ms = std::chrono::duration<double, std::milli>(
        model_file_load_end - model_file_load_start).count();

    std::cout << "[OK] Model file size: "
              << model_size
              << " bytes\n";

    // ========================================================
    // Assignment 6: Inspect model header and alignment
    // ========================================================

    if (!inspect_model_header(loader, model_size)) {
        return 1;
    }

    // ========================================================
    // Assignment 7: Load Program
    // ========================================================

    const auto load_start =
        std::chrono::steady_clock::now();

    auto program_result = Program::load(
        &loader,
        Program::Verification::InternalConsistency
    );

    const auto load_end =
        std::chrono::steady_clock::now();

    if (!program_result.ok()) {
        std::cerr << "[ERROR] Failed to load Program from "
                  << model_path
                  << "; error code: "
                  << static_cast<std::uint32_t>(
                         program_result.error()
                     )
                  << '\n';

        return 1;
    }

    auto& program = program_result.get();

    const std::chrono::duration<double, std::milli>
        load_duration = load_end - load_start;

    std::cout << "[OK] Program loaded successfully\n";

    std::cout << "[OK] Program loading time: "
              << load_duration.count()
              << " ms\n";

    // ========================================================
    // Assignment 7: Validate forward method
    // ========================================================

    if (!validate_forward_method(program)) {
        return 1;
    }

    // ========================================================
    // Assignment 8: Method Metadata
    // ========================================================

    const auto metadata_inspection_start = std::chrono::steady_clock::now();
    auto meta_result = program.method_meta("forward");

    if (!meta_result.ok()) {
        std::cerr << "[ERROR] Failed to load metadata for "
                  << model_path
                  << "; error code: "
                  << static_cast<std::uint32_t>(
                         meta_result.error()
                     )
                  << '\n';

        return 1;
    }

    const auto& meta = meta_result.get();

    std::cout << "[OK] Method metadata retrieved: forward\n";

    const std::size_t input_count = meta.num_inputs();
    const std::size_t output_count = meta.num_outputs();

    std::cout << "[OK] Number of inputs: "
              << input_count << '\n';

    std::cout << "[OK] Number of outputs: "
              << output_count << '\n';

    if (input_count != 1 || output_count != 1) {
        std::cerr << "[ERROR] Expected one input and one output\n";
        return 1;
    }

    for (std::size_t index = 0; index < input_count; ++index) {
        auto tag_result = meta.input_tag(index);
        if (!tag_result.ok()) {
            std::cerr << "[ERROR] Input tag lookup failed: "
                      << static_cast<std::uint32_t>(tag_result.error()) << '\n';
            return 1;
        }
        if (tag_result.get() != Tag::Tensor) {
            std::cerr << "[ERROR] Expected tensor input\n";
            return 1;
        }
        std::cout << "[OK] Input[" << index << "] tag: Tensor\n";
        auto tensor_result = meta.input_tensor_meta(index);
        if (!tensor_result.ok()) {
            std::cerr << "[ERROR] Input metadata lookup failed: "
                      << static_cast<std::uint32_t>(tensor_result.error()) << '\n';
            return 1;
        }
        if (!inspect_tensor_metadata(tensor_result.get(), "Input", index,
                                     {1, 3, 32, 32}, input.size() * sizeof(float))) {
            return 1;
        }
    }

    for (std::size_t index = 0; index < output_count; ++index) {
        auto tag_result = meta.output_tag(index);
        if (!tag_result.ok()) {
            std::cerr << "[ERROR] Output tag lookup failed: "
                      << static_cast<std::uint32_t>(tag_result.error()) << '\n';
            return 1;
        }
        if (tag_result.get() != Tag::Tensor) {
            std::cerr << "[ERROR] Expected tensor output\n";
            return 1;
        }
        std::cout << "[OK] Output[" << index << "] tag: Tensor\n";
        auto tensor_result = meta.output_tensor_meta(index);
        if (!tensor_result.ok()) {
            std::cerr << "[ERROR] Output metadata lookup failed: "
                      << static_cast<std::uint32_t>(tensor_result.error()) << '\n';
            return 1;
        }
        if (!inspect_tensor_metadata(tensor_result.get(), "Output", index,
                                     {1, 10}, kOutputElements * sizeof(float))) {
            return 1;
        }
    }
    std::cout << "[OK] TinyCNN model contract validated\n";

    // Assignment 8.8–8.9: Discover planned memory requirements.
    const std::size_t planned_buffer_count = meta.num_memory_planned_buffers();
    std::vector<std::size_t> planned_buffer_sizes;
    planned_buffer_sizes.reserve(planned_buffer_count);
    std::size_t total_planned_memory = 0;

    std::cout << "[OK] Number of memory-planned buffers: "
              << planned_buffer_count << '\n';
    for (std::size_t index = 0; index < planned_buffer_count; ++index) {
        auto size_result = meta.memory_planned_buffer_size(index);
        if (!size_result.ok()) {
            std::cerr << "[ERROR] Planned buffer size lookup failed at " << index
                      << ": " << static_cast<std::uint32_t>(size_result.error()) << '\n';
            return 1;
        }
        std::size_t size = 0;
        if (!checked_buffer_size(size_result.get(), size)) {
            std::cerr << "[ERROR] Invalid planned buffer size\n";
            return 1;
        }
        if (size > std::numeric_limits<std::size_t>::max() - total_planned_memory) {
            std::cerr << "[ERROR] Total planned memory overflow\n";
            return 1;
        }
        // Preserve order and zero-sized entries for Assignment 9.
        planned_buffer_sizes.push_back(size);
        total_planned_memory += size;
        std::cout << "[OK] Planned buffer[" << index << "] size: "
                  << size << " bytes\n";
    }
    std::cout << "[OK] Total planned memory: " << total_planned_memory << " bytes ("
              << static_cast<double>(total_planned_memory) / 1024.0 << " KiB)\n";
    const auto metadata_inspection_end = std::chrono::steady_clock::now();
    const double metadata_inspection_ms = std::chrono::duration<double, std::milli>(
        metadata_inspection_end - metadata_inspection_start).count();

    const auto execution_memory_allocation_start =
        std::chrono::steady_clock::now();

    // ========================================================
    // Assignment 9: Memory allocation
    // ========================================================
    static_assert(
        kMethodMemorySize <= std::numeric_limits<std::uint32_t>::max(),
        "Method memory size exceeds allocator capacity limit"
    );

    auto method_buffer =
        std::make_unique<std::uint8_t[]>(kMethodMemorySize);
    std::cout << "[OK] Method arena allocated: " << kMethodMemorySize
              << " bytes\n";

    std::uint8_t* method_base = method_buffer.get();
    const auto address = reinterpret_cast<std::uintptr_t>(method_base);

    if (method_base == nullptr || address % kBufferAlignment != 0) {
        std::cerr << "[ERROR] Method buffer is null or not aligned to "
                  << kBufferAlignment << " bytes\n";
        return 1;
    }
    std::cout << "[OK] Method buffer address: "
              << static_cast<void*>(method_base) << '\n';
    std::cout << "[OK] Method buffer alignment verified\n";

    auto method_allocator = MemoryAllocator(
        static_cast<std::uint32_t>(kMethodMemorySize), method_base);
    std::cout << "[OK] Method allocator constructed\n";

    const std::size_t allocator_capacity = method_allocator.size();
    const std::size_t allocator_used = method_allocator.used_size();
    const std::size_t allocator_free = method_allocator.free_size();
    if (allocator_capacity != kMethodMemorySize || allocator_used != 0 ||
        allocator_free != allocator_capacity) {
        std::cerr << "[ERROR] Method allocator statistics are inconsistent\n";
        return 1;
    }
    std::cout << "[OK] Method allocator capacity: " << allocator_capacity
              << " bytes\n";
    std::cout << "[OK] Method allocator used: " << allocator_used << " bytes\n";
    std::cout << "[OK] Method allocator free: " << allocator_free << " bytes\n";


    // ========================================================
    // Assignment 9.4: Planned memory allocation
    // ========================================================

    std::vector<std::unique_ptr<std::uint8_t[]>> planned_buffers;

    std::size_t total_allocated_memory = 0;

    try {
        planned_buffers.reserve(planned_buffer_sizes.size());

        for (std::size_t index = 0;
             index < planned_buffer_sizes.size();
             ++index) {

            const std::size_t buffer_size =
                planned_buffer_sizes[index];

            // Preserve zero-sized logical buffer entries.
            const std::size_t allocation_size =
                buffer_size == 0 ? 1 : buffer_size;

            // Allocate backing memory.
            std::unique_ptr<std::uint8_t[]> buffer(
                new (std::nothrow) std::uint8_t[allocation_size]
            );

            // Validate allocation.
            if (!buffer) {
                std::cerr
                    << "[ERROR] Failed to allocate planned buffer["
                    << index << "]"
                    << "\nRequested size: "
                    << allocation_size << " bytes\n";

                return 1;
            }

            // Retrieve the borrowed raw pointer.
            std::uint8_t* base_address = buffer.get();

            const std::uintptr_t address =
                reinterpret_cast<std::uintptr_t>(base_address);

            // Validate alignment for nonempty buffers.
            if (buffer_size != 0 &&
                address % kBufferAlignment != 0) {

                std::cerr
                    << "[ERROR] Planned buffer[" << index
                    << "] alignment validation failed\n";

                return 1;
            }

            // Prevent overflow when calculating allocated capacity.
            if (allocation_size >
                std::numeric_limits<std::size_t>::max() -
                    total_allocated_memory) {

                std::cerr
                    << "[ERROR] Total allocated memory overflow\n";

                return 1;
            }

            // Transfer ownership into the vector.
            planned_buffers.push_back(std::move(buffer));

            total_allocated_memory += allocation_size;

            // Print allocation details.
            std::cout
                << "[OK] Planned buffer[" << index << "] allocated\n"
                << "     Logical size: " << buffer_size << " bytes\n"
                << "     Allocated size: " << allocation_size << " bytes\n"
                << "     Address: "
                << static_cast<const void*>(
                       planned_buffers[index].get()
                   )
                << '\n';

            if (buffer_size != 0) {
                std::cout
                    << "     Alignment: Verified ("
                    << kBufferAlignment << " bytes)\n";
            } else {
                std::cout
                    << "     Empty buffer placeholder\n";
            }
        }
    } catch (const std::bad_alloc&) {
        std::cerr
            << "[ERROR] Planned memory allocation failed\n";

        return 1;
    }

    // Validate buffer count.
    if (planned_buffers.size() != planned_buffer_sizes.size()) {
        std::cerr
            << "[ERROR] Planned buffer count mismatch\n";

        return 1;
    }

    // Validate backing pointers.
    for (std::size_t index = 0;
         index < planned_buffers.size();
         ++index) {

        if (!planned_buffers[index]) {
            std::cerr
                << "[ERROR] Invalid planned buffer["
                << index << "]\n";

            return 1;
        }
    }

    std::cout << "[OK] All planned buffers allocated successfully\n";

    std::cout
        << "[OK] Planned buffer count: "
        << planned_buffers.size() << '\n';

    std::cout
        << "[OK] Total logical planned memory: "
        << total_planned_memory << " bytes\n";

    std::cout
        << "[OK] Total allocated planned backing memory: "
        << total_allocated_memory << " bytes\n";


    // ========================================================
    // Assignment 9.5: Construct planned memory Span views
    // ========================================================

    // Validate backing buffer count.
    if (planned_buffers.size() != planned_buffer_sizes.size()) {
        std::cerr
            << "[ERROR] Planned buffer count mismatch\n";

        return 1;
    }

    // Store individual non-owning memory views.
    std::vector<Span<std::uint8_t>> planned_spans;

    try {
        planned_spans.reserve(planned_buffer_sizes.size());

        for (std::size_t index = 0;
             index < planned_buffer_sizes.size();
             ++index) {

            // Retrieve backing memory address.
            auto base_address = planned_buffers[index].get();

            // Retrieve logical buffer size.
            const std::size_t buffer_size =
                planned_buffer_sizes[index];

            // Validate backing pointer.
            if (buffer_size != 0 && base_address == nullptr) {
                std::cerr
                    << "[ERROR] Invalid backing pointer for buffer["
                    << index << "]\n";

                return 1;
            }

            // Construct individual Span.
            Span<std::uint8_t> span(
                base_address,
                buffer_size
            );

            // Store Span in the vector.
            planned_spans.push_back(span);

            // Validate stored Span.
            if (planned_spans[index].data() != base_address ||
                planned_spans[index].size() != buffer_size) {

                std::cerr
                    << "[ERROR] Invalid planned Span["
                    << index << "]\n";

                return 1;
            }

            // Print individual Span details.
            std::cout
                << "[OK] Planned Span[" << index << "] constructed\n"
                << "     Address: "
                << static_cast<const void*>(
                       planned_spans[index].data()
                   )
                << '\n'
                << "     Size: "
                << planned_spans[index].size()
                << " bytes\n";
        }
    } catch (const std::bad_alloc&) {
        std::cerr
            << "[ERROR] Failed to allocate Span descriptors\n";

        return 1;
    }

    // Validate individual Span count.
    if (planned_spans.size() != planned_buffer_sizes.size()) {
        std::cerr
            << "[ERROR] Planned Span count mismatch\n";

        return 1;
    }

    std::cout
        << "[OK] Individual Span count: "
        << planned_spans.size() << '\n';

    // ========================================================
    // Construct outer Span
    // ========================================================

    Span<Span<std::uint8_t>> planned_memory_view(
        planned_spans.data(),
        planned_spans.size()
    );

    // Validate outer Span pointer and size.
    if (planned_memory_view.data() != planned_spans.data() ||
        planned_memory_view.size() != planned_spans.size()) {

        std::cerr
            << "[ERROR] Invalid outer planned memory Span\n";

        return 1;
    }

    std::cout
        << "[OK] Outer Span constructed\n"
        << "[OK] Outer Span size: "
        << planned_memory_view.size() << '\n';

    // ========================================================
    // Validate complete planned memory structure
    // ========================================================

    for (std::size_t index = 0;
         index < planned_memory_view.size();
         ++index) {

        const auto& inner_span = planned_memory_view[index];

        // Validate backing pointer.
        if (inner_span.data() != planned_buffers[index].get()) {
            std::cerr
                << "[ERROR] Backing pointer mismatch at index "
                << index << '\n';

            return 1;
        }

        // Validate logical size.
        if (inner_span.size() != planned_buffer_sizes[index]) {
            std::cerr
                << "[ERROR] Logical size mismatch at index "
                << index << '\n';

            return 1;
        }
    }

    std::cout
        << "[OK] All backing pointers verified\n"
        << "[OK] All logical sizes verified\n"
        << "[OK] Planned memory views ready\n";

    // Do not modify planned_spans or release planned_buffers
    // while planned_memory_view is being used.

    // ========================================================
    // Assignment 9.6: Construct HierarchicalAllocator
    // ========================================================

    HierarchicalAllocator planned_allocator(planned_memory_view);
    std::cout << "========== Assignment 9.6 ==========\n"
              << "[OK] HierarchicalAllocator constructed\n"
              << "[OK] Planned memory regions: "
              << planned_memory_view.size() << '\n'
              << "[OK] Total logical planned memory: "
              << total_planned_memory << " bytes\n";

    std::size_t verified_nonempty_buffers = 0;
    for (std::size_t index = 0;
         index < planned_buffer_sizes.size();
         ++index) {
        const std::size_t buffer_size = planned_buffer_sizes[index];
        if (buffer_size == 0) {
            continue;
        }
        if (index > std::numeric_limits<std::uint32_t>::max()) {
            std::cerr << "[ERROR] Planned buffer index exceeds API range\n";
            return 1;
        }

        const auto memory_id = static_cast<std::uint32_t>(index);
        auto base_result = planned_allocator.get_offset_address(
            memory_id, 0, 1);
        if (!base_result.ok()) {
            std::cerr << "[ERROR] Base address resolution failed for buffer["
                      << index << "], error "
                      << static_cast<std::uint32_t>(base_result.error()) << '\n';
            return 1;
        }
        if (base_result.get() != planned_buffers[index].get()) {
            std::cerr << "[ERROR] Base address mismatch for buffer["
                      << index << "]\n";
            return 1;
        }
        std::cout << "[OK] Buffer[" << index
                  << "] base address verified\n";

        auto repeated_result = planned_allocator.get_offset_address(
            memory_id, 0, 1);
        if (!repeated_result.ok() ||
            repeated_result.get() != base_result.get()) {
            std::cerr << "[ERROR] Repeated base resolution changed address for buffer["
                      << index << "]\n";
            return 1;
        }

        if (buffer_size >= 32) {
            auto offset_result = planned_allocator.get_offset_address(
                memory_id, 16, 16);
            if (!offset_result.ok()) {
                std::cerr << "[ERROR] Offset address resolution failed for buffer["
                          << index << "], error "
                          << static_cast<std::uint32_t>(offset_result.error())
                          << '\n';
                return 1;
            }
            auto* expected_address = planned_buffers[index].get() + 16;
            if (offset_result.get() != expected_address) {
                std::cerr << "[ERROR] Offset address mismatch for buffer["
                          << index << "]\n";
                return 1;
            }
            auto repeated_offset = planned_allocator.get_offset_address(
                memory_id, 16, 16);
            if (!repeated_offset.ok() ||
                repeated_offset.get() != offset_result.get()) {
                std::cerr << "[ERROR] Repeated offset resolution changed address for buffer["
                          << index << "]\n";
                return 1;
            }
            std::cout << "[OK] Buffer[" << index
                      << "] offset address verified\n";
        }
        ++verified_nonempty_buffers;
    }

    std::cout << "[OK] All nonempty planned buffers verified\n"
              << "[OK] Verified nonempty buffers: "
              << verified_nonempty_buffers << '\n'
              << "[OK] HierarchicalAllocator ready\n";


    // ========================================================
    // Assignment 9.7: Temporary memory allocation
    // ========================================================

    std::cout << "\n========== Temporary Memory ==========\n";

    // Allocate temporary backing memory.
    std::unique_ptr<std::uint8_t[]> temp_buffer(
        new (std::nothrow) std::uint8_t[kTempMemorySize]
    );

    // Validate allocation.
    if (!temp_buffer) {
        std::cerr
            << "[ERROR] Failed to allocate temporary memory\n";

        return 1;
    }

    // Retrieve backing memory pointer.
    std::uint8_t* temp_base = temp_buffer.get();

    // Validate base address alignment.
    const std::uintptr_t temp_address =
        reinterpret_cast<std::uintptr_t>(temp_base);

    if (temp_address % kBufferAlignment != 0) {
        std::cerr
            << "[ERROR] Temporary buffer alignment failed\n";

        return 1;
    }

    std::cout
        << "[OK] Temporary backing memory allocated\n"
        << "     Address: "
        << static_cast<const void*>(temp_base) << '\n'
        << "     Capacity: "
        << kTempMemorySize << " bytes\n"
        << "     Alignment: "
        << kBufferAlignment << " bytes verified\n";

    // Construct temporary memory allocator.
    MemoryAllocator temp_allocator(
        static_cast<std::uint32_t>(kTempMemorySize),
        temp_base
    );

    // Validate initial allocator state.
    if (temp_allocator.size() != kTempMemorySize ||
        temp_allocator.used_size() != 0 ||
        temp_allocator.free_size() != kTempMemorySize) {

        std::cerr
            << "[ERROR] Invalid temporary allocator state\n";

        return 1;
    }

    std::cout
        << "[OK] Temporary allocator constructed\n"
        << "     Capacity: "
        << temp_allocator.size() << " bytes\n"
        << "     Used: "
        << temp_allocator.used_size() << " bytes\n"
        << "     Free: "
        << temp_allocator.free_size() << " bytes\n";

    // ========================================================
    // Assignment 9.8: Construct MemoryManager
    // ========================================================

    std::cout << "\n========== MemoryManager ==========\n";

    // Connect all three allocators.
    MemoryManager memory_manager(
        &method_allocator,
        &planned_allocator,
        &temp_allocator
    );

    // Validate method allocator.
    if (memory_manager.method_allocator() != &method_allocator) {
        std::cerr
            << "[ERROR] Method allocator mismatch\n";

        return 1;
    }

    std::cout << "[OK] Method allocator verified\n";

    // Validate planned allocator.
    if (memory_manager.planned_memory() != &planned_allocator) {
        std::cerr
            << "[ERROR] Planned allocator mismatch\n";

        return 1;
    }

    std::cout << "[OK] Planned allocator verified\n";

    // Validate temporary allocator.
    if (memory_manager.temp_allocator() != &temp_allocator) {
        std::cerr
            << "[ERROR] Temporary allocator mismatch\n";

        return 1;
    }

    std::cout << "[OK] Temporary allocator verified\n";

    std::cout << "[OK] MemoryManager constructed successfully\n";
    const auto execution_memory_allocation_end = std::chrono::steady_clock::now();
    const double execution_memory_allocation_ms =
        std::chrono::duration<double, std::milli>(
            execution_memory_allocation_end - execution_memory_allocation_start)
            .count();

    // ========================================================
    // Execution memory capacity summary
    // ========================================================

    const std::size_t method_capacity =
        method_allocator.size();

    const std::size_t temp_capacity =
        temp_allocator.size();

    const std::size_t planned_capacity =
        total_allocated_memory;

    const std::size_t max_size =
        std::numeric_limits<std::size_t>::max();

    // Check method + planned capacity overflow.
    if (planned_capacity > max_size - method_capacity) {
        std::cerr
            << "[ERROR] Execution memory capacity overflow\n";

        return 1;
    }

    const std::size_t persistent_capacity =
        method_capacity + planned_capacity;

    // Check remaining addition overflow.
    if (temp_capacity > max_size - persistent_capacity) {
        std::cerr
            << "[ERROR] Execution memory capacity overflow\n";

        return 1;
    }

    const std::size_t total_execution_capacity =
        persistent_capacity + temp_capacity;

    std::cout
        << "\n========== Execution Memory Summary ==========\n"

        << "Method memory capacity: "
        << method_capacity << " bytes\n"

        << "Planned logical memory: "
        << total_planned_memory << " bytes\n"

        << "Planned backing memory: "
        << planned_capacity << " bytes\n"

        << "Temporary memory capacity: "
        << temp_capacity << " bytes\n"

        << "Total execution backing capacity: "
        << total_execution_capacity << " bytes\n"

        << "Total execution backing capacity: "
        << static_cast<double>(total_execution_capacity)
            / (1024.0 * 1024.0)
        << " MiB\n";

    std::cout
        << "[OK] All memory allocators initialized\n"
        << "[OK] MemoryManager ready for Method loading\n";

    // ========================================================
    // Assignment 9.9: Load executable Method
    // ========================================================

    std::cout << "\n========== Method Initialization ==========\n";
    const char* method_name = "forward";
    const std::size_t method_used_before = method_allocator.used_size();
    const std::size_t temp_used_before = temp_allocator.used_size();

    std::cout << "[OK] Loading Method: " << method_name << '\n';
    const auto method_load_start = std::chrono::steady_clock::now();
    auto method_result = program.load_method(method_name, &memory_manager);
    const auto method_load_end = std::chrono::steady_clock::now();
    const double method_load_ms =
        std::chrono::duration<double, std::milli>(
            method_load_end - method_load_start).count();

    if (!method_result.ok()) {
        std::cerr << "[ERROR] Failed to load Method: " << method_name
                  << "; error code: "
                  << static_cast<std::uint32_t>(method_result.error())
                  << "\nMethod arena used: " << method_allocator.used_size()
                  << " bytes\nTemporary arena used: " << temp_allocator.used_size()
                  << " bytes\nElapsed: " << method_load_ms << " ms\n";
        return 1;
    }

    // The Result owns the Method; keep it alive until all uses finish.
    auto& method = method_result.get();
    const std::size_t method_input_count = method.inputs_size();
    const std::size_t method_output_count = method.outputs_size();
    if (method_input_count != input_count || method_output_count != output_count) {
        std::cerr << "[ERROR] Initialized Method I/O counts mismatch\n";
        return 1;
    }
    std::cout << "[OK] Method loaded successfully\n"
              << "[OK] Method loading latency: " << method_load_ms << " ms\n"
              << "[OK] Method inputs: " << method_input_count << '\n'
              << "[OK] Method outputs: " << method_output_count << '\n';
    const auto rss_after_initialization = edgeflow::process_memory::resident_bytes();

    const std::size_t method_used_after = method_allocator.used_size();
    const std::size_t method_free_after = method_allocator.free_size();
    const std::size_t temp_used_after = temp_allocator.used_size();
    const std::size_t temp_free_after = temp_allocator.free_size();
    if (method_used_after < method_used_before ||
        method_used_after > method_capacity ||
        method_free_after != method_capacity - method_used_after ||
        temp_used_after > temp_capacity ||
        temp_free_after != temp_capacity - temp_used_after) {
        std::cerr << "[ERROR] Allocator statistics are inconsistent\n";
        return 1;
    }
    const std::size_t method_load_memory = method_used_after - method_used_before;
    const double method_utilization = 100.0 * method_used_after / method_capacity;
    std::cout << "\n========== Method Memory Statistics ==========\n"
              << "Capacity: " << method_capacity << " bytes\n"
              << "Used before loading: " << method_used_before << " bytes\n"
              << "Used after loading: " << method_used_after << " bytes\n"
              << "Initialization memory: " << method_load_memory << " bytes\n"
              << "Free memory: " << method_free_after << " bytes\n"
              << "Utilization: " << method_utilization << "%\n"
              << "\n========== Temporary Memory Statistics ==========\n"
              << "Capacity: " << temp_capacity << " bytes\n"
              << "Used before loading: " << temp_used_before << " bytes\n"
              << "Used after loading: " << temp_used_after << " bytes\n"
              << "Free memory: " << temp_free_after << " bytes\n";

    // ========================================================
    // Assignment 9.10: Ownership and lifetime management
    // ========================================================
    // All owners are declared before their borrowers in this scope.
    // Reverse destruction: Method Result -> MemoryManager -> temp allocator
    // -> temp buffer -> planned allocator -> Span views -> planned buffers
    // -> method allocator -> method buffer -> metadata -> Program -> loader.
    // Never reset method_allocator or mutate the Span vector while Method lives.
    // The following checks verify current wiring, not lifetime safety in general.
    if (memory_manager.method_allocator() != &method_allocator ||
        memory_manager.planned_memory() != &planned_allocator ||
        memory_manager.temp_allocator() != &temp_allocator ||
        planned_memory_view.data() != planned_spans.data() ||
        planned_memory_view.size() != planned_spans.size()) {
        std::cerr << "[ERROR] Memory dependency mismatch\n";
        return 1;
    }
    std::cout << "[OK] Method initialization complete\n"
              << "[OK] Method ready for input binding\n";

    const auto input_preparation_start = std::chrono::steady_clock::now();

    // ========================================================
    // Assignment 10: Construct and bind the input Tensor
    // ========================================================

    std::cout << "\n========== Assignment 10: Input Binding ==========\n";
    if (input_count != 1) {
        std::cerr << "[ERROR] TinyCNN runner expects exactly one input\n";
        return 1;
    }

    auto input_info_result = meta.input_tensor_meta(0);
    if (!input_info_result.ok()) {
        std::cerr << "[ERROR] Input Tensor metadata lookup failed: "
                  << static_cast<std::uint32_t>(input_info_result.error()) << '\n';
        return 1;
    }
    const auto& input_info = input_info_result.get();
    if (!input_info.is_memory_planned()) {
        std::cerr << "[ERROR] TinyCNN input is not memory-planned; copy semantics are not valid\n";
        return 1;
    }
    using InputTensor = executorch::aten::Tensor;
    using InputTensorImpl = executorch::aten::TensorImpl;
    using InputSizes = InputTensorImpl::SizesType;
    using InputDimOrder = InputTensorImpl::DimOrderType;
    using InputStrides = InputTensorImpl::StridesType;

    std::vector<InputSizes> input_sizes(
        input_info.sizes().begin(), input_info.sizes().end());
    std::vector<InputDimOrder> input_dim_order(
        input_info.dim_order().begin(), input_info.dim_order().end());
    std::vector<InputStrides> input_strides(input_sizes.size());
    if (input_sizes.empty() || input_dim_order.size() != input_sizes.size()) {
        std::cerr << "[ERROR] Invalid input Tensor metadata rank\n";
        return 1;
    }

    std::size_t running_stride = 1;
    for (std::size_t position = input_dim_order.size(); position > 0; --position) {
        const std::size_t dimension = input_dim_order[position - 1];
        if (dimension >= input_sizes.size() || input_sizes[dimension] < 0 ||
            running_stride > static_cast<std::size_t>(
                std::numeric_limits<InputStrides>::max())) {
            std::cerr << "[ERROR] Invalid or overflowing input tensor layout\n";
            return 1;
        }
        input_strides[dimension] = static_cast<InputStrides>(running_stride);
        const auto size = static_cast<std::size_t>(input_sizes[dimension]);
        if (size != 0 && running_stride >
                std::numeric_limits<std::size_t>::max() / size) {
            std::cerr << "[ERROR] Input tensor stride calculation overflow\n";
            return 1;
        }
        running_stride *= size;
    }
    if (running_stride != input.size() ||
        input_info.scalar_type() != ScalarType::Float ||
        input_info.nbytes() != input.size() * sizeof(float)) {
        std::cerr << "[ERROR] Input storage does not match model metadata\n";
        return 1;
    }

    std::vector<float> repeat_input = input;
    if (!repeat_input_path.empty() && !read_input(repeat_input_path, repeat_input)) {
        return 1;
    }
    if (repeat_input.size() != input.size()) {
        std::cerr << "[ERROR] Repeated input size differs from model input\n";
        return 1;
    }

    // Input storage and metadata are application-owned. TensorImpl and Tensor
    // borrow them; EValue holds only a Tensor handle. The Method copies this
    // memory-planned input during set_input(), so it does not borrow this input.
    InputTensorImpl input_tensor_impl(
        input_info.scalar_type(),
        static_cast<ssize_t>(input_sizes.size()),
        input_sizes.data(),
        input.data(),
        input_dim_order.data(),
        input_strides.data(),
        executorch::runtime::TensorShapeDynamism::STATIC);
    InputTensor input_tensor(&input_tensor_impl);
    if (input_tensor.dim() != static_cast<ssize_t>(input_sizes.size()) ||
        input_tensor.numel() != static_cast<ssize_t>(input.size()) ||
        input_tensor.nbytes() != input_info.nbytes() ||
        input_tensor.const_data_ptr<float>() != input.data()) {
        std::cerr << "[ERROR] Constructed input Tensor failed validation\n";
        return 1;
    }
    std::cout << "[OK] Input TensorImpl constructed\n"
              << "[OK] Input Tensor constructed: " << input_tensor.numel()
              << " elements, " << input_tensor.nbytes() << " bytes\n"
              << "[OK] Input Tensor references application-owned input storage\n";

    InputTensorImpl repeat_tensor_impl(
        input_info.scalar_type(),
        static_cast<ssize_t>(input_sizes.size()),
        input_sizes.data(),
        repeat_input.data(),
        input_dim_order.data(),
        input_strides.data(),
        executorch::runtime::TensorShapeDynamism::STATIC);
    InputTensor repeat_tensor(&repeat_tensor_impl);
    executorch::runtime::EValue repeat_input_value(repeat_tensor);

    executorch::runtime::EValue input_value(input_tensor);
    if (!input_value.isTensor() || !repeat_input_value.isTensor() ||
        input_value.toTensor().unsafeGetTensorImpl() != &input_tensor_impl ||
        repeat_input_value.toTensor().unsafeGetTensorImpl() != &repeat_tensor_impl) {
        std::cerr << "[ERROR] Input EValue does not contain expected Tensor\n";
        return 1;
    }
    const double input_preparation_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - input_preparation_start).count();
    std::cout << "[OK] Input EValue constructed and validated\n"
              << "[OK] Input preparation latency: " << input_preparation_ms << " ms\n";

    const auto initial_binding_start = std::chrono::steady_clock::now();
    const auto set_input_error = method.set_input(input_value, 0);
    if (set_input_error != executorch::runtime::Error::Ok) {
        std::cerr << "[ERROR] Method::set_input failed: "
                  << static_cast<std::uint32_t>(set_input_error) << '\n';
        return 1;
    }

    const double initial_binding_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - initial_binding_start).count();

    // TinyCNN's input is memory-planned, so set_input copies data into the
    // Method's planned input tensor storage. Verify that storage is distinct
    // and contains the exact source bytes. get_input() is deprecated upstream,
    // but is the available direct inspection accessor in this checkout.
    const auto& bound_input = method.get_input(0).toTensor();
    if (bound_input.const_data_ptr<float>() == input.data() ||
        bound_input.nbytes() != input_tensor.nbytes() ||
        std::memcmp(bound_input.const_data_ptr<float>(), input.data(),
                    input_tensor.nbytes()) != 0) {
        std::cerr << "[ERROR] Memory-planned input copy validation failed\n";
        return 1;
    }

    const float original_first_input = input.front();
    input.front() = original_first_input + 1.0f;
    if (input.front() == original_first_input) {
        std::cerr << "[ERROR] Source-mutation test did not change Float32 value\n";
        input.front() = original_first_input;
        return 1;
    }
    const bool storage_is_independent =
        bound_input.const_data_ptr<float>()[0] == original_first_input;
    input.front() = original_first_input;
    if (!storage_is_independent) {
        std::cerr << "[ERROR] Method input aliases source storage unexpectedly\n";
        return 1;
    }

    if (negative_input_tests) {
        executorch::runtime::EValue wrong_type_input(std::int64_t{7});
        const auto wrong_type_error = method.set_input(wrong_type_input, 0);
        const auto invalid_index_error = method.set_input(input_value, input_count);
        if (wrong_type_error == executorch::runtime::Error::Ok ||
            invalid_index_error == executorch::runtime::Error::Ok ||
            std::memcmp(bound_input.const_data_ptr<float>(), input.data(),
                        input_tensor.nbytes()) != 0) {
            std::cerr << "[ERROR] Input binding negative tests failed\n";
            return 1;
        }
        std::cout << "[OK] Wrong type and invalid input index rejected\n"
                  << "[OK] Rejected input calls preserved bound tensor data\n";
        return 0;
    }

    std::cout << "[OK] Method::set_input succeeded\n"
              << "[OK] TinyCNN input explicitly confirmed memory-planned\n"
              << "[OK] Memory-planned input uses separate Method storage\n"
              << "[OK] Source mutation does not change bound input\n"
              << "[OK] Input metadata arrays and data outlive borrowing Tensor handles\n"
              << "[OK] Input binding latency: " << initial_binding_ms << " ms\n";

    // ========================================================
    // Assignment 11/12: Execute, benchmark and extract results
    // ========================================================
    if (lifecycle_only) {
        std::cout << "[OK] Lifecycle-only initialization completed\n";
        return 0;
    }
    if (method.outputs_size() != 1) {
        std::cerr << "[ERROR] Expected exactly one inference output\n";
        return 1;
    }
    auto output_info_result = meta.output_tensor_meta(0);
    if (!output_info_result.ok()) {
        std::cerr << "[ERROR] Output metadata lookup failed: "
                  << static_cast<std::uint32_t>(output_info_result.error()) << '\n';
        return 1;
    }
    const auto& output_info = output_info_result.get();
    std::vector<executorch::runtime::EValue> output_values(method.outputs_size());
    const auto extract_output = [&](std::vector<float>& destination,
                                    double& retrieve_ms,
                                    double& copy_ms) -> bool {
        const auto retrieve_start = std::chrono::steady_clock::now();
        const auto status = method.get_outputs(output_values.data(), output_values.size());
        const auto retrieve_end = std::chrono::steady_clock::now();
        retrieve_ms = std::chrono::duration<double, std::milli>(
            retrieve_end - retrieve_start).count();
        if (status != executorch::runtime::Error::Ok) {
            std::cerr << "[ERROR] Output retrieval failed: "
                      << static_cast<std::uint32_t>(status) << '\n';
            return false;
        }
        if (!output_values[0].isTensor()) {
            std::cerr << "[ERROR] Model output is not a Tensor\n";
            return false;
        }
        const auto& tensor = output_values[0].toTensor();
        if (tensor.scalar_type() != ScalarType::Float ||
            tensor.dim() != static_cast<ssize_t>(output_info.sizes().size()) ||
            tensor.numel() != static_cast<ssize_t>(kOutputElements) ||
            tensor.nbytes() != output_info.nbytes() ||
            tensor.nbytes() != kOutputElements * sizeof(float) ||
            tensor.const_data_ptr<float>() == nullptr) {
            std::cerr << "[ERROR] Inference output metadata/storage mismatch\n";
            return false;
        }
        for (std::size_t dimension = 0;
             dimension < output_info.sizes().size(); ++dimension) {
            if (tensor.size(static_cast<ssize_t>(dimension)) !=
                output_info.sizes()[dimension]) {
                std::cerr << "[ERROR] Inference output shape mismatch\n";
                return false;
            }
        }
        const auto copy_start = std::chrono::steady_clock::now();
        destination.assign(tensor.const_data_ptr<float>(),
                           tensor.const_data_ptr<float>() + tensor.numel());
        const auto copy_end = std::chrono::steady_clock::now();
        copy_ms = std::chrono::duration<double, std::milli>(
            copy_end - copy_start).count();
        return destination.size() == kOutputElements;
    };

    std::vector<double> binding_samples;
    std::vector<double> execution_samples;
    std::vector<double> retrieval_samples;
    std::vector<double> copy_samples;
    std::vector<double> end_to_end_samples;
    std::vector<float> application_output;
    std::vector<float> output_snapshot;
    std::size_t successful_iterations = 0;
    std::size_t failed_iterations = 0;
    double measured_wall_ms = 0.0;

    for (std::size_t iteration = 0; iteration < warmup_iterations; ++iteration) {
        const auto bind_status = method.set_input(input_value, 0);
        if (bind_status != executorch::runtime::Error::Ok) {
            std::cerr << "[ERROR] Warm-up input binding failed: "
                      << static_cast<std::uint32_t>(bind_status) << '\n';
            ++failed_iterations;
            return 1;
        }
        const auto status = method.execute();
        if (status != executorch::runtime::Error::Ok) {
            std::cerr << "[ERROR] Warm-up inference failed: "
                      << static_cast<std::uint32_t>(status) << '\n';
            ++failed_iterations;
            return 1;
        }
    }
    const auto rss_after_warmup = edgeflow::process_memory::resident_bytes();

    const auto measured_wall_start = std::chrono::steady_clock::now();
    for (std::size_t iteration = 0; iteration < measured_iterations; ++iteration) {
        const auto end_to_end_start = std::chrono::steady_clock::now();
        const auto bind_start = std::chrono::steady_clock::now();
        const auto bind_status = method.set_input(input_value, 0);
        const auto bind_end = std::chrono::steady_clock::now();
        if (bind_status != executorch::runtime::Error::Ok) {
            std::cerr << "[ERROR] Measured input binding failed: "
                      << static_cast<std::uint32_t>(bind_status) << '\n';
            ++failed_iterations;
            break;
        }
        const auto execute_start = std::chrono::steady_clock::now();
        const auto status = method.execute();
        const auto execute_end = std::chrono::steady_clock::now();
        if (status != executorch::runtime::Error::Ok) {
            std::cerr << "[ERROR] Measured inference failed: "
                      << static_cast<std::uint32_t>(status) << '\n';
            ++failed_iterations;
            break;
        }
        double retrieve_ms = 0.0;
        double copy_ms = 0.0;
        if (!extract_output(application_output, retrieve_ms, copy_ms)) {
            ++failed_iterations;
            break;
        }
        const auto end_to_end_end = std::chrono::steady_clock::now();
        binding_samples.push_back(std::chrono::duration<double, std::milli>(
            bind_end - bind_start).count());
        execution_samples.push_back(std::chrono::duration<double, std::milli>(
            execute_end - execute_start).count());
        retrieval_samples.push_back(retrieve_ms);
        copy_samples.push_back(copy_ms);
        end_to_end_samples.push_back(std::chrono::duration<double, std::milli>(
            end_to_end_end - end_to_end_start).count());
        ++successful_iterations;
    }
    const auto measured_wall_end = std::chrono::steady_clock::now();
    measured_wall_ms = std::chrono::duration<double, std::milli>(
        measured_wall_end - measured_wall_start).count();
    if (failed_iterations != 0 || successful_iterations != measured_iterations) {
        std::cerr << "[ERROR] Benchmark/inference incomplete: "
                  << successful_iterations << " successful, " << failed_iterations
                  << " failed\n";
        return 1;
    }
    output_snapshot = application_output;

    // Validate a second input independently when provided, then rebind the
    // original input and confirm its result reproduces the first output.
    const executorch::runtime::EValue& second_value =
        repeat_input_path.empty() ? input_value : repeat_input_value;
    const std::vector<float>& second_source =
        repeat_input_path.empty() ? input : repeat_input;
    const auto second_bind = method.set_input(second_value, 0);
    if (second_bind != executorch::runtime::Error::Ok) {
        std::cerr << "[ERROR] Repeated input binding failed: "
                  << static_cast<std::uint32_t>(second_bind) << '\n';
        return 1;
    }
    const auto& rebound_tensor = method.get_input(0).toTensor();
    if (rebound_tensor.const_data_ptr<float>() == second_source.data() ||
        rebound_tensor.nbytes() != second_source.size() * sizeof(float) ||
        std::memcmp(rebound_tensor.const_data_ptr<float>(), second_source.data(),
                    rebound_tensor.nbytes()) != 0) {
        std::cerr << "[ERROR] Rebound input copy validation failed\n";
        return 1;
    }
    const auto second_execute = method.execute();
    if (second_execute != executorch::runtime::Error::Ok) {
        std::cerr << "[ERROR] Repeated inference failed: "
                  << static_cast<std::uint32_t>(second_execute) << '\n';
        return 1;
    }
    std::vector<float> second_output;
    double second_retrieval_ms = 0.0;
    double second_copy_ms = 0.0;
    if (!extract_output(second_output, second_retrieval_ms, second_copy_ms)) {
        return 1;
    }

    const auto original_rebind = method.set_input(input_value, 0);
    if (original_rebind != executorch::runtime::Error::Ok) {
        std::cerr << "[ERROR] Original input rebind failed\n";
        return 1;
    }
    const auto original_execute = method.execute();
    if (original_execute != executorch::runtime::Error::Ok) {
        std::cerr << "[ERROR] Reproducing original inference failed: "
                  << static_cast<std::uint32_t>(original_execute) << '\n';
        return 1;
    }
    std::vector<float> reproduced_output;
    double reproduced_retrieval_ms = 0.0;
    double reproduced_copy_ms = 0.0;
    if (!extract_output(reproduced_output, reproduced_retrieval_ms,
                        reproduced_copy_ms)) {
        return 1;
    }
    for (std::size_t index = 0; index < kOutputElements; ++index) {
        const float tolerance = 1e-5f + 1e-4f * std::abs(output_snapshot[index]);
        if (std::abs(reproduced_output[index] - output_snapshot[index]) > tolerance) {
            std::cerr << "[ERROR] Original-input reproduction mismatch at "
                      << index << '\n';
            return 1;
        }
    }
    if (application_output != output_snapshot) {
        std::cerr << "[ERROR] Application-owned first output changed after reuse\n";
        return 1;
    }

    std::vector<float> expected_output;
    bool parity_available = false;
    double maximum_absolute_error = 0.0;
    double mean_absolute_error = 0.0;
    double root_mean_squared_error = 0.0;
    std::size_t parity_mismatches = 0;
    if (!expected_output_path.empty()) {
        if (!read_expected_output(expected_output_path, expected_output)) return 1;
        parity_available = true;
        double squared_error_sum = 0.0;
        for (std::size_t index = 0; index < kOutputElements; ++index) {
            const double absolute_error = std::abs(
                static_cast<double>(application_output[index]) - expected_output[index]);
            maximum_absolute_error = std::max(maximum_absolute_error, absolute_error);
            mean_absolute_error += absolute_error;
            squared_error_sum += absolute_error * absolute_error;
            if (absolute_error > 1e-5 + 1e-4 * std::abs(expected_output[index])) {
                ++parity_mismatches;
            }
        }
        mean_absolute_error /= kOutputElements;
        root_mean_squared_error = std::sqrt(squared_error_sum / kOutputElements);
        if (parity_mismatches != 0) {
            std::cerr << "[ERROR] Native output differs from expected reference at "
                      << parity_mismatches << " elements\n";
            return 1;
        }
    }

    if (!write_output(output_path, application_output)) return 1;
    if (!repeat_output_path.empty() && !write_output(repeat_output_path, second_output)) {
        return 1;
    }

    const auto rss_after_benchmark = edgeflow::process_memory::resident_bytes();
    const auto peak_rss = edgeflow::process_memory::peak_resident_bytes();
    const auto execution_stats = summarize_latencies(execution_samples);
    const auto end_to_end_stats = summarize_latencies(end_to_end_samples);
    const auto binding_stats = summarize_latencies(binding_samples);
    const auto retrieval_stats = summarize_latencies(retrieval_samples);
    const auto copy_stats = summarize_latencies(copy_samples);
    const double execution_sum = std::accumulate(
        execution_samples.begin(), execution_samples.end(), 0.0);
    const double end_to_end_sum = std::accumulate(
        end_to_end_samples.begin(), end_to_end_samples.end(), 0.0);
    const double execution_throughput = execution_sum > 0.0
        ? successful_iterations * 1000.0 / execution_sum : 0.0;
    const double end_to_end_throughput = measured_wall_ms > 0.0
        ? successful_iterations * 1000.0 / measured_wall_ms : 0.0;
    const double method_utilization_percent = method_capacity == 0 ? 0.0
        : 100.0 * method_allocator.used_size() / method_capacity;

    std::cout << "[OK] Inference successful: " << successful_iterations
              << " measured, " << warmup_iterations << " warm-up iterations\n"
              << "[OK] Execution latency mean: " << execution_stats.mean << " ms\n"
              << "[OK] End-to-end latency mean: " << end_to_end_stats.mean << " ms\n"
              << "[OK] Rebound input inference independently retrieved\n"
              << "[OK] Rebinding original input reproduced output within tolerance\n"
              << "[OK] First application-owned output remained unchanged\n"
              << "[OK] Actual inference output written: "
              << application_output.size() * sizeof(float) << " bytes\n";
    if (parity_available) {
        std::cout << "[OK] PyTorch parity: " << parity_mismatches
                  << " mismatches; max absolute error "
                  << maximum_absolute_error << '\n';
    }

    if (!json_path.empty()) {
        std::ofstream json(json_path, std::ios::trunc);
        if (!json) {
            std::cerr << "[ERROR] Unable to create benchmark JSON: " << json_path << '\n';
            return 1;
        }
        json << "{\n  \"model\": \"tinycnn\",\n"
             << "  \"runtime\": \"executorch\",\n"
#ifdef NDEBUG
             << "  \"build_type\": \"Release\",\n"
#else
             << "  \"build_type\": \"Debug\",\n"
#endif
             << "  \"warmup_iterations\": " << warmup_iterations << ",\n"
             << "  \"measured_iterations\": " << measured_iterations << ",\n"
             << "  \"successful_iterations\": " << successful_iterations << ",\n"
             << "  \"failed_iterations\": " << failed_iterations << ",\n"
             << "  \"initialization_ms\": {\"model_file_load\": "
             << model_file_load_ms << ", \"program_load\": "
             << load_duration.count() << ", \"metadata_inspection\": "
             << metadata_inspection_ms << ", \"execution_memory_allocation\": "
             << execution_memory_allocation_ms << ", \"method_load\": "
             << method_load_ms << "},\n"
             << "  \"input_preparation_ms\": " << input_preparation_ms << ",\n"
             << "  \"initial_input_binding_ms\": " << initial_binding_ms << ",\n"
             << "  \"input_binding_latency_ms\": "; write_latency_json(json, binding_stats);
        json << ",\n  \"execution_latency_ms\": "; write_latency_json(json, execution_stats);
        json << ",\n  \"output_retrieval_latency_ms\": "; write_latency_json(json, retrieval_stats);
        json << ",\n  \"output_copy_latency_ms\": "; write_latency_json(json, copy_stats);
        json << ",\n  \"end_to_end_latency_ms\": "; write_latency_json(json, end_to_end_stats);
        json << ",\n  \"throughput_inferences_per_second\": {\"execution\": "
             << execution_throughput << ", \"end_to_end\": "
             << end_to_end_throughput << "},\n"
             << "  \"memory\": {\"method_capacity_bytes\": " << method_capacity
             << ", \"method_used_bytes\": " << method_allocator.used_size()
             << ", \"method_free_bytes\": " << method_allocator.free_size()
             << ", \"method_utilization_percent\": " << method_utilization_percent
             << ", \"planned_logical_bytes\": " << total_planned_memory
             << ", \"planned_backing_bytes\": " << total_allocated_memory
             << ", \"temporary_capacity_bytes\": " << temp_capacity
             << ", \"temporary_used_after_execution_bytes\": "
             << temp_allocator.used_size()
             << ", \"total_explicit_capacity_bytes\": "
             << total_execution_capacity
             << ", \"application_input_bytes\": " << input.size() * sizeof(float)
             << ", \"application_output_bytes\": "
             << 3 * application_output.size() * sizeof(float) << "},\n"
             << "  \"process_memory\": {\"rss_before_model_load_bytes\": ";
        write_optional_bytes(json, rss_before_model_load);
        json << ", \"rss_after_initialization_bytes\": ";
        write_optional_bytes(json, rss_after_initialization);
        json << ", \"rss_after_warmup_bytes\": ";
        write_optional_bytes(json, rss_after_warmup);
        json << ", \"rss_after_benchmark_bytes\": ";
        write_optional_bytes(json, rss_after_benchmark);
        json << ", \"peak_rss_bytes\": ";
        write_optional_bytes(json, peak_rss);
        json << "},\n  \"numerical_parity\": ";
        if (parity_available) {
            json << "{\"atol\":1e-5,\"rtol\":1e-4,\"mismatches\":"
                 << parity_mismatches << ",\"max_absolute_error\":"
                 << maximum_absolute_error << ",\"mean_absolute_error\":"
                 << mean_absolute_error << ",\"rmse\":"
                 << root_mean_squared_error << '}';
        } else {
            json << "null";
        }
        json << ",\n  \"environment\": {\"architecture\": \""
#if defined(__aarch64__) || defined(__arm64__)
             << "arm64"
#elif defined(__x86_64__)
             << "x86_64"
#else
             << "unknown"
#endif
             << "\", \"compiler\": \"" << __VERSION__ << "\"}\n}\n";
        if (!json) {
            std::cerr << "[ERROR] Failed writing benchmark JSON\n";
            return 1;
        }
    }

    return 0;
} catch (const std::bad_alloc&) {
    std::cerr << "[ERROR] Memory allocation failed\n";
    return 1;
} catch (const std::length_error& error) {
    std::cerr << "[ERROR] Invalid allocation length: " << error.what() << '\n';
    return 1;
}
