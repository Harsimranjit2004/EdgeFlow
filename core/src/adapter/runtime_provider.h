#pragma once

#include <edgeflow/ef_runtime.h>

#include "adapter/runtime_adapter.h"

#include <memory>

namespace edgeflow::adapter {

// Provider registration is internal; no public vendor selector is exposed.
void set_runtime_provider(
    RuntimeAdapterFactory factory,
    RuntimeCapabilityProbe probe);

void clear_runtime_provider();

std::unique_ptr<RuntimeAdapter> create_registered_runtime_adapter();

// Returns false when no provider is registered; out is left untouched.
bool probe_registered_runtime_capabilities(ef_runtime_capabilities_t* out);

}  // namespace edgeflow::adapter
