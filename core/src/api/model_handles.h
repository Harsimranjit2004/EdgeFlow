#pragma once

#include <edgeflow/ef_model.h>

#include "model/model_registry.h"

#include <memory>

namespace edgeflow::api {

// Looks up an opaque registry token. Returns null for null/stale/foreign tokens.
std::shared_ptr<edgeflow::model::ModelRegistry> acquire_model_registry(ef_model_registry_t* handle);

}  // namespace edgeflow::api
