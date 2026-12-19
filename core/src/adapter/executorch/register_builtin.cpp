#include "adapter/executorch/register_builtin.h"

#include "adapter/executorch/executorch_adapter.h"
#include "engine/engine.h"

#include <cstdio>
#include <memory>
#include <string>

namespace edgeflow::adapter::executorch {
namespace {

bool ends_with_pte(const std::string& name) {
    return name.size() > 4 && name.compare(name.size() - 4, 4, ".pte") == 0;
}

bool is_readable_model_file(const std::string& name) {
    if (!ends_with_pte(name)) return false;
    std::FILE* file = std::fopen(name.c_str(), "rb");
    if (file == nullptr) return false;
    std::fclose(file);
    return true;
}

}  // namespace

void register_builtin_resolver() {
    // Explicit register_executor entries always win; this resolver only sees
    // names the map does not know, and answers null for anything that is not an
    // existing .pte file (so a bogus name still yields EF_NOT_FOUND).
    Engine::set_executor_resolver(
        [](const std::string& name) -> std::shared_ptr<ExecutionInterface> {
            if (!is_readable_model_file(name)) return nullptr;
            return std::make_shared<ExecuTorchAdapter>(name);
        });
}

void clear_builtin_resolver() {
    Engine::set_executor_resolver(nullptr);
}

}  // namespace edgeflow::adapter::executorch
