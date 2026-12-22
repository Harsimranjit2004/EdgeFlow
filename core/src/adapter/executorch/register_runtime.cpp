#include "adapter/executorch/register_runtime.h"

#include "adapter/executorch/executorch_capabilities.h"
#include "adapter/executorch/executorch_runtime_adapter.h"
#include "adapter/runtime_provider.h"

namespace edgeflow::adapter::executorch {
namespace {

std::unique_ptr<RuntimeAdapter> make_adapter() {
    return create_executorch_runtime_adapter();
}

void probe_capabilities(ef_runtime_capabilities_t* out) {
    if (out == nullptr) return;
    *out = executorch_runtime_capability_snapshot();
}

}  // namespace

void register_builtin_runtime_provider() {
    edgeflow::adapter::set_runtime_provider(&make_adapter, &probe_capabilities);
}

void clear_builtin_runtime_provider() {
    edgeflow::adapter::clear_runtime_provider();
}

}  // namespace edgeflow::adapter::executorch
