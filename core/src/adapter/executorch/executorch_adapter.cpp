// W3-A02 build skeleton.
//
// This translation unit exists so the adapter target compiles and links against
// the ExecuTorch archives with the real headers. The load / allocator / bind /
// execute / outputs path lands in W3-A03–A08; until then the stubs throw.
#include "adapter/executorch/executorch_adapter.h"

#include "adapter/executorch/executorch_error.h"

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

#include <stdexcept>
#include <utility>

namespace edgeflow::adapter::executorch {

using ::executorch::extension::FileDataLoader;
using ::executorch::runtime::Error;
using ::executorch::runtime::HierarchicalAllocator;
using ::executorch::runtime::MemoryAllocator;
using ::executorch::runtime::MemoryManager;
using ::executorch::runtime::Method;
using ::executorch::runtime::MethodMeta;
using ::executorch::runtime::Program;
using ::executorch::runtime::Tag;
using ::executorch::runtime::TensorInfo;

struct ExecuTorchAdapter::Impl final {
    std::string model_path;
    std::string method_name;
    TensorSpec input_spec;
    TensorSpec output_spec;
};

ExecuTorchAdapter::ExecuTorchAdapter(std::string model_path,
                                     std::string method_name,
                                     std::size_t method_arena_bytes,
                                     std::size_t temp_arena_bytes)
    : impl_(std::make_unique<Impl>()) {
    (void)method_arena_bytes;
    (void)temp_arena_bytes;
    // Touching the runtime initializer proves this object really links the
    // ExecuTorch platform archive, not just its headers.
    ::executorch::runtime::runtime_init();
    impl_->model_path = std::move(model_path);
    impl_->method_name = std::move(method_name);
}

ExecuTorchAdapter::~ExecuTorchAdapter() = default;

const TensorSpec& ExecuTorchAdapter::input_spec() const noexcept {
    return impl_->input_spec;
}

const TensorSpec& ExecuTorchAdapter::output_spec() const noexcept {
    return impl_->output_spec;
}

void ExecuTorchAdapter::warm() {
    throw std::runtime_error("ExecuTorch adapter warm lands in W3-A03");
}

std::shared_ptr<Buffer> ExecuTorchAdapter::execute(const Buffer& input) {
    (void)input;
    // Reference the error mapper so the map table is linked into this archive.
    if (map_et_error(Error::NotImplemented) == EF_NOT_SUPPORTED) {
        throw std::runtime_error("ExecuTorch adapter execute lands in W3-A03");
    }
    throw std::runtime_error("ExecuTorch adapter execute lands in W3-A03");
}

}  // namespace edgeflow::adapter::executorch
