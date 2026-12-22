#include "adapter/runtime_provider.h"

#include <mutex>

namespace edgeflow::adapter {
namespace {

std::mutex g_provider_mutex;
RuntimeAdapterFactory g_factory = nullptr;
RuntimeCapabilityProbe g_probe = nullptr;

}  // namespace

void set_runtime_provider(
    RuntimeAdapterFactory factory,
    RuntimeCapabilityProbe probe) {
    std::lock_guard<std::mutex> lock(g_provider_mutex);
    g_factory = factory;
    g_probe = probe;
}

void clear_runtime_provider() {
    std::lock_guard<std::mutex> lock(g_provider_mutex);
    g_factory = nullptr;
    g_probe = nullptr;
}

std::unique_ptr<RuntimeAdapter> create_registered_runtime_adapter() {
    RuntimeAdapterFactory factory = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_provider_mutex);
        factory = g_factory;
    }
    if (factory == nullptr) return nullptr;
    return std::unique_ptr<RuntimeAdapter>(factory());
}

bool probe_registered_runtime_capabilities(ef_runtime_capabilities_t* out) {
    RuntimeCapabilityProbe probe = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_provider_mutex);
        probe = g_probe;
    }
    if (probe == nullptr || out == nullptr) return false;
    probe(out);
    return true;
}

}  // namespace edgeflow::adapter
