// W3-A03 — model validation, Program load and TensorSpec derivation.
//
// The loader, Program and metadata are validated from the model itself; no
// TinyCNN shape, dtype or method name is hard-coded. Allocators, the
// MemoryManager and load_method land in W3-A04.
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

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace edgeflow::adapter::executorch {
namespace {

using ::executorch::aten::ScalarType;
using ::executorch::extension::FileDataLoader;
using ::executorch::runtime::Error;
using ::executorch::runtime::HierarchicalAllocator;
using ::executorch::runtime::MemoryAllocator;
using ::executorch::runtime::MemoryManager;
using ::executorch::runtime::Method;
using ::executorch::runtime::MethodMeta;
using ::executorch::runtime::Program;
using ::executorch::runtime::Result;
using ::executorch::runtime::Tag;
using ::executorch::runtime::TensorInfo;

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

struct ExecuTorchAdapter::Impl final {
    // Declared in construction order; destroyed in reverse. Program keeps a
    // pointer to the loader, so the loader result is declared before it.
    std::string model_path;
    std::string method_name;
    std::optional<Result<FileDataLoader>> loader_result;
    std::optional<Result<Program>> program_result;

    // Copied contract and binding scratch used by the Method in W3-A05.
    TensorSpec input_spec;
    TensorSpec output_spec;
    ScalarType input_scalar_type = ScalarType::Undefined;
    ScalarType output_scalar_type = ScalarType::Undefined;
    std::vector<::executorch::aten::TensorImpl::SizesType> input_sizes;
    std::vector<::executorch::aten::TensorImpl::DimOrderType> input_dim_order;
    std::vector<::executorch::aten::TensorImpl::StridesType> input_strides;

    void load(const std::string& path, const std::string& method);
    void warm();
    std::shared_ptr<Buffer> execute(const Buffer& input);
};

void ExecuTorchAdapter::Impl::load(const std::string& path, const std::string& method) {
    model_path = path;
    method_name = method;

    if (model_path.empty()) {
        fail(EF_INVALID_ARGUMENT, "Model path must not be empty");
    }
    if (method_name.empty()) {
        fail(EF_INVALID_ARGUMENT, "Method name must not be empty");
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
        input_strides[dimension] =
            static_cast<::executorch::aten::TensorImpl::StridesType>(running_stride);
        running_stride *= static_cast<std::size_t>(input_spec.shape[dimension]);
    }
}

void ExecuTorchAdapter::Impl::warm() {
    throw std::runtime_error("ExecuTorch adapter warm lands in W3-A04");
}

std::shared_ptr<Buffer> ExecuTorchAdapter::Impl::execute(const Buffer& input) {
    (void)input;
    throw std::runtime_error("ExecuTorch adapter execute lands in W3-A04");
}

ExecuTorchAdapter::ExecuTorchAdapter(std::string model_path,
                                     std::string method_name,
                                     std::size_t method_arena_bytes,
                                     std::size_t temp_arena_bytes)
    : impl_(std::make_unique<Impl>()) {
    (void)method_arena_bytes;
    (void)temp_arena_bytes;
    impl_->load(model_path, method_name);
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
