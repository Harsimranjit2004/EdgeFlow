// W3-A04..A08 — allocators, MemoryManager, Method load, input binding,
// execution, error mapping, output copy and lifecycle for the EdgeFlow
// ExecuTorch adapter. Loader, Program and metadata validation (W3-A03) are
// driven from the model itself; no TinyCNN shape, dtype or method name is
// hard-coded here.
#include "adapter/executorch/executorch_adapter.h"

#include "adapter/executorch/executorch_error.h"
#include "error/status_error.h"
#include "tensor/dtype.h"

#include <executorch/extension/data_loader/file_data_loader.h>
#include <executorch/runtime/core/evalue.h>
#include <executorch/runtime/core/exec_aten/exec_aten.h>
#include <executorch/runtime/core/hierarchical_allocator.h>
#include <executorch/runtime/core/memory_allocator.h>
#include <executorch/runtime/core/span.h>
#include <executorch/runtime/core/tag.h>
#include <executorch/runtime/executor/memory_manager.h>
#include <executorch/runtime/executor/method.h>
#include <executorch/runtime/executor/method_meta.h>
#include <executorch/runtime/executor/program.h>
#include <executorch/runtime/platform/runtime.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace edgeflow::adapter::executorch {
namespace {

using ::executorch::aten::ScalarType;
using ::executorch::aten::Tensor;
using ::executorch::aten::TensorImpl;
using ::executorch::extension::FileDataLoader;
using ::executorch::runtime::Error;
using ::executorch::runtime::EValue;
using ::executorch::runtime::HierarchicalAllocator;
using ::executorch::runtime::MemoryAllocator;
using ::executorch::runtime::MemoryManager;
using ::executorch::runtime::Method;
using ::executorch::runtime::MethodMeta;
using ::executorch::runtime::Program;
using ::executorch::runtime::Result;
using ::executorch::runtime::Span;
using ::executorch::runtime::Tag;
using ::executorch::runtime::TensorInfo;
using ::executorch::runtime::TensorShapeDynamism;

constexpr std::size_t kBufferAlignment = alignof(std::max_align_t);

[[noreturn]] void fail(ef_status_t status, const std::string& message) {
    throw error::StatusError(status, message);
}

// Only scalar types that have an EdgeFlow wire type are accepted. Anything else
// is a model contract the adapter cannot represent, not a runtime fault.
ef_dtype_t dtype_from_scalar_type(ScalarType type) noexcept {
    switch (type) {
        case ScalarType::Float:
            return EF_DTYPE_FLOAT32;
        case ScalarType::Half:
            return EF_DTYPE_FLOAT16;
        case ScalarType::Char:
            return EF_DTYPE_INT8;
        case ScalarType::Byte:
            return EF_DTYPE_UINT8;
        case ScalarType::Int:
            return EF_DTYPE_INT32;
        case ScalarType::Long:
            return EF_DTYPE_INT64;
        case ScalarType::Bool:
            return EF_DTYPE_BOOL;
        default:
            return EF_DTYPE_UNKNOWN;
    }
}

// Derives the EdgeFlow TensorSpec from ExecuTorch tensor metadata. Rejects
// anything the EdgeFlow contract cannot describe (rank, dtype, layout,
// overflow, byte-count mismatch) with EF_NOT_SUPPORTED.
TensorSpec build_tensor_spec(const TensorInfo& info, const char* role) {
    const auto sizes = info.sizes();
    const auto dim_order = info.dim_order();
    constexpr std::size_t kMax = std::numeric_limits<std::size_t>::max();

    if (sizes.empty() || sizes.size() > EF_MAX_TENSOR_RANK) {
        fail(EF_NOT_SUPPORTED, std::string(role) + " rank is outside the supported range");
    }
    if (dim_order.size() != sizes.size()) {
        fail(EF_NOT_SUPPORTED, std::string(role) + " dimension order is incomplete");
    }

    const ef_dtype_t dtype = dtype_from_scalar_type(info.scalar_type());
    if (dtype == EF_DTYPE_UNKNOWN) {
        fail(EF_NOT_SUPPORTED, std::string(role) + " scalar type is not supported");
    }

    TensorSpec spec;
    spec.dtype = dtype;
    spec.rank = static_cast<std::uint32_t>(sizes.size());

    std::size_t elements = 1;
    for (std::size_t index = 0; index < sizes.size(); ++index) {
        if (dim_order[index] != index) {
            fail(EF_NOT_SUPPORTED, std::string(role) + " layout is not contiguous row-major");
        }
        if (sizes[index] <= 0) {
            fail(EF_NOT_SUPPORTED, std::string(role) + " has a non-positive dimension");
        }
        const auto dimension = static_cast<std::size_t>(sizes[index]);
        if (elements > kMax / dimension) {
            fail(EF_NOT_SUPPORTED, std::string(role) + " element count overflows");
        }
        spec.shape[index] = static_cast<std::int64_t>(sizes[index]);
        elements *= dimension;
    }

    std::size_t stride = 1;
    for (std::size_t index = sizes.size(); index > 0; --index) {
        spec.strides[index - 1] = stride;
        stride *= static_cast<std::size_t>(spec.shape[index - 1]);
    }

    spec.element_count = elements;
    const std::size_t element_size = dtype_size(dtype);
    if (element_size == 0 || elements > kMax / element_size) {
        fail(EF_NOT_SUPPORTED, std::string(role) + " byte count overflows");
    }
    spec.byte_count = elements * element_size;
    if (info.nbytes() != spec.byte_count) {
        fail(EF_NOT_SUPPORTED, std::string(role) + " byte count does not match its shape");
    }
    return spec;
}

}  // namespace

// Members are declared in construction order and destroyed in reverse, which is
// the order ExecuTorch requires (ADR-0005):
//   Method -> MemoryManager -> allocators -> arena bytes -> Program -> loader.
struct ExecuTorchAdapter::Impl final {
    std::string model_path;
    std::string method_name;

    std::optional<Result<FileDataLoader>> loader_result;
    std::optional<Result<Program>> program_result;

    std::vector<std::uint8_t> method_arena;
    std::vector<std::unique_ptr<std::uint8_t[]>> planned_buffers;
    std::vector<Span<std::uint8_t>> planned_spans;
    Span<Span<std::uint8_t>> planned_memory_view{};
    std::vector<std::uint8_t> temp_arena;

    std::optional<MemoryAllocator> method_allocator;
    std::optional<HierarchicalAllocator> planned_allocator;
    std::optional<MemoryAllocator> temp_allocator;
    std::optional<MemoryManager> memory_manager;

    std::optional<Result<Method>> method_result;

    // Copied contract and per-call binding scratch. The Method may retain the
    // tensor wrapper between calls, so the arrays these point at live as long
    // as the adapter itself.
    TensorSpec input_spec;
    TensorSpec output_spec;
    ScalarType input_scalar_type = ScalarType::Undefined;
    ScalarType output_scalar_type = ScalarType::Undefined;
    std::vector<TensorImpl::SizesType> input_sizes;
    std::vector<TensorImpl::DimOrderType> input_dim_order;
    std::vector<TensorImpl::StridesType> input_strides;
    bool warmed = false;

    void load(const std::string& path,
              const std::string& method,
              std::size_t method_arena_bytes,
              std::size_t temp_arena_bytes);
    void warm();
    std::shared_ptr<Buffer> execute(const Buffer& input);
};

void ExecuTorchAdapter::Impl::load(const std::string& path,
                                   const std::string& method,
                                   std::size_t method_arena_bytes,
                                   std::size_t temp_arena_bytes) {
    model_path = path;
    method_name = method;

    if (model_path.empty()) {
        fail(EF_INVALID_ARGUMENT, "Model path must not be empty");
    }
    if (method_name.empty()) {
        fail(EF_INVALID_ARGUMENT, "Method name must not be empty");
    }
    if (method_arena_bytes == 0 ||
        method_arena_bytes > std::numeric_limits<std::uint32_t>::max()) {
        fail(EF_INVALID_ARGUMENT, "Method arena size is outside the supported range");
    }
    if (temp_arena_bytes == 0 ||
        temp_arena_bytes > std::numeric_limits<std::uint32_t>::max()) {
        fail(EF_INVALID_ARGUMENT, "Temporary arena size is outside the supported range");
    }

    // ExecuTorch's platform layer must be initialised once before loading.
    static std::once_flag runtime_once;
    std::call_once(runtime_once, [] { ::executorch::runtime::runtime_init(); });

    // 1. Loader. Program keeps a pointer to it, so the Result is retained here.
    auto loader = FileDataLoader::from(model_path.c_str(), kBufferAlignment);
    if (!loader.ok()) {
        fail(map_et_error(loader.error()), "Failed to open model file: " + model_path);
    }
    loader_result.emplace(std::move(loader));
    auto& loader_ref = loader_result->get();

    // 2. Program.
    auto program = Program::load(&loader_ref, Program::Verification::InternalConsistency);
    if (!program.ok()) {
        fail(map_et_error(program.error()), "ExecuTorch Program load failed: " + model_path);
    }
    program_result.emplace(std::move(program));
    auto& program_ref = program_result->get();

    // 3. Method metadata: validate the contract before allocating anything.
    auto meta = program_ref.method_meta(method_name.c_str());
    if (!meta.ok()) {
        fail(map_et_error(meta.error()),
             "ExecuTorch method metadata lookup failed: " + method_name);
    }
    const MethodMeta& method_meta = meta.get();

    if (method_meta.num_inputs() != 1 || method_meta.num_outputs() != 1) {
        fail(EF_NOT_SUPPORTED, "W3 adapter supports exactly one input and one output");
    }
    auto input_tag = method_meta.input_tag(0);
    if (!input_tag.ok() || input_tag.get() != Tag::Tensor) {
        fail(EF_NOT_SUPPORTED, "Input 0 is not a tensor");
    }
    auto output_tag = method_meta.output_tag(0);
    if (!output_tag.ok() || output_tag.get() != Tag::Tensor) {
        fail(EF_NOT_SUPPORTED, "Output 0 is not a tensor");
    }
    auto input_info = method_meta.input_tensor_meta(0);
    if (!input_info.ok()) {
        fail(map_et_error(input_info.error()), "Input tensor metadata lookup failed");
    }
    auto output_info = method_meta.output_tensor_meta(0);
    if (!output_info.ok()) {
        fail(map_et_error(output_info.error()), "Output tensor metadata lookup failed");
    }

    input_spec = build_tensor_spec(input_info.get(), "input");
    output_spec = build_tensor_spec(output_info.get(), "output");
    input_scalar_type = input_info.get().scalar_type();
    output_scalar_type = output_info.get().scalar_type();

    const auto sizes = input_info.get().sizes();
    const auto dim_order = input_info.get().dim_order();
    input_sizes.assign(sizes.begin(), sizes.end());
    input_dim_order.assign(dim_order.begin(), dim_order.end());
    input_strides.assign(sizes.size(), 0);
    std::size_t running_stride = 1;
    for (std::size_t position = dim_order.size(); position > 0; --position) {
        const std::size_t dimension = dim_order[position - 1];
        input_strides[dimension] = static_cast<TensorImpl::StridesType>(running_stride);
        running_stride *= static_cast<std::size_t>(input_spec.shape[dimension]);
    }

    // 4. Planned buffers, sized from metadata. A zero-sized logical region still
    // gets one byte so its span has a valid non-null pointer.
    const std::size_t planned_count = method_meta.num_memory_planned_buffers();
    planned_buffers.reserve(planned_count);
    planned_spans.reserve(planned_count);
    for (std::size_t index = 0; index < planned_count; ++index) {
        auto size = method_meta.memory_planned_buffer_size(index);
        if (!size.ok()) {
            fail(map_et_error(size.error()), "Planned buffer size lookup failed");
        }
        if (size.get() < 0) {
            fail(EF_RUNTIME_ERROR, "Planned buffer size is negative");
        }
        const auto logical = static_cast<std::size_t>(size.get());
        const std::size_t allocation = logical == 0 ? 1 : logical;
        std::unique_ptr<std::uint8_t[]> buffer(new std::uint8_t[allocation]);
        planned_spans.emplace_back(buffer.get(), logical);
        planned_buffers.emplace_back(std::move(buffer));
    }
    planned_memory_view = Span<Span<std::uint8_t>>(planned_spans.data(), planned_spans.size());

    // 5. Arena storage, then allocators, then the MemoryManager. Member order
    // keeps backing memory alive past the allocators that borrow it and the
    // Method that uses the allocators.
    method_arena.resize(method_arena_bytes);
    temp_arena.resize(temp_arena_bytes);

    method_allocator.emplace(static_cast<std::uint32_t>(method_arena_bytes),
                             method_arena.data());
    planned_allocator.emplace(planned_memory_view);
    temp_allocator.emplace(static_cast<std::uint32_t>(temp_arena_bytes),
                           temp_arena.data());
    memory_manager.emplace(&*method_allocator, &*planned_allocator, &*temp_allocator);

    // 6. Load the executable Method through the MemoryManager.
    auto loaded_method = program_ref.load_method(method_name.c_str(), &*memory_manager);
    if (!loaded_method.ok()) {
        fail(map_et_error(loaded_method.error()),
             "ExecuTorch Method load failed: " + method_name);
    }
    method_result.emplace(std::move(loaded_method));

    const auto& loaded = method_result->get();
    if (loaded.inputs_size() != 1 || loaded.outputs_size() != 1) {
        fail(EF_NOT_SUPPORTED, "Loaded method does not expose one input and one output");
    }
}

void ExecuTorchAdapter::Impl::warm() {
    if (warmed) return;
    std::vector<std::uint8_t> zeros(input_spec.byte_count, 0);
    auto buffer = Buffer::copy_from(zeros.data(), zeros.size());
    (void)execute(*buffer);
    warmed = true;
}

std::shared_ptr<Buffer> ExecuTorchAdapter::Impl::execute(const Buffer& input) {
    if (!method_result) {
        fail(EF_INVALID_STATE, "ExecuTorch adapter has no loaded method");
    }
    if (input.size() != input_spec.byte_count) {
        fail(EF_INVALID_ARGUMENT, "Input buffer size does not match the model contract");
    }
    auto& method = method_result->get();

    // TensorImpl borrows the caller's bytes for this call; the Method only reads
    // them (a memory-planned input is copied by set_input). The wrapper is local
    // and rebound before every run, so a previous call's EValue is never read.
    void* data = const_cast<std::byte*>(input.data());
    TensorImpl input_impl(
        input_scalar_type,
        static_cast<ssize_t>(input_sizes.size()),
        input_sizes.data(),
        data,
        input_dim_order.data(),
        input_strides.data(),
        TensorShapeDynamism::STATIC);
    Tensor input_tensor(&input_impl);
    EValue input_value(input_tensor);

    const Error bind_error = method.set_input(input_value, 0);
    if (bind_error != Error::Ok) {
        fail(map_et_error(bind_error), "ExecuTorch set_input failed");
    }

    const Error run_error = method.execute();
    if (run_error != Error::Ok) {
        fail(map_et_error(run_error), "ExecuTorch execute failed");
    }

    std::array<EValue, 1> outputs;
    const Error output_error = method.get_outputs(outputs.data(), outputs.size());
    if (output_error != Error::Ok) {
        fail(map_et_error(output_error), "ExecuTorch get_outputs failed");
    }
    if (!outputs[0].isTensor()) {
        fail(EF_RUNTIME_ERROR, "Model output is not a tensor");
    }

    const Tensor& tensor = outputs[0].toTensor();
    if (tensor.scalar_type() != output_scalar_type ||
        tensor.dim() != static_cast<ssize_t>(output_spec.rank) ||
        tensor.nbytes() != output_spec.byte_count) {
        fail(EF_RUNTIME_ERROR, "Model output does not match the declared contract");
    }
    for (std::uint32_t dimension = 0; dimension < output_spec.rank; ++dimension) {
        if (static_cast<std::int64_t>(tensor.size(static_cast<ssize_t>(dimension))) !=
            output_spec.shape[dimension]) {
            fail(EF_RUNTIME_ERROR, "Model output shape does not match the declared contract");
        }
    }

    const void* output_data = tensor.const_data_ptr();
    if (output_data == nullptr) {
        fail(EF_RUNTIME_ERROR, "Model output storage is null");
    }
    // Copied now, so the result is independent of the Method arena (ADR-0001).
    return Buffer::copy_from(output_data, output_spec.byte_count);
}

ExecuTorchAdapter::ExecuTorchAdapter(std::string model_path,
                                     std::string method_name,
                                     std::size_t method_arena_bytes,
                                     std::size_t temp_arena_bytes)
    : impl_(std::make_unique<Impl>()) {
    // A throwing load leaves impl_ destroyed and no adapter published; the C
    // boundary translates the StatusError to its status.
    impl_->load(model_path, method_name, method_arena_bytes, temp_arena_bytes);
}

ExecuTorchAdapter::~ExecuTorchAdapter() = default;

const TensorSpec& ExecuTorchAdapter::input_spec() const noexcept {
    return impl_->input_spec;
}

const TensorSpec& ExecuTorchAdapter::output_spec() const noexcept {
    return impl_->output_spec;
}

void ExecuTorchAdapter::warm() {
    impl_->warm();
}

std::shared_ptr<Buffer> ExecuTorchAdapter::execute(const Buffer& input) {
    return impl_->execute(input);
}

}  // namespace edgeflow::adapter::executorch
