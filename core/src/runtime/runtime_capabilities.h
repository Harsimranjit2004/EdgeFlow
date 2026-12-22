#pragma once

#include <edgeflow/ef_runtime.h>

#include <string>

namespace edgeflow::runtime {

// Validates the capability record. When require_snapshot_key is true the
// snapshot_key must match the canonical facts hash.
ef_status_t validate_capabilities(
    const ef_runtime_capabilities_t& capabilities,
    bool require_snapshot_key,
    std::string* error);

// Validates facts and writes snapshot_key = SHA-256(canonical core text).
ef_status_t finalize_capabilities(
    ef_runtime_capabilities_t* capabilities,
    std::string* error);

// Canonical core text (no snapshot_key line) and full serialization.
std::string canonical_core_text(const ef_runtime_capabilities_t& capabilities);
std::string serialize_capabilities(const ef_runtime_capabilities_t& capabilities);

bool capabilities_stale(
    const ef_runtime_capabilities_t& snapshot,
    const ef_runtime_capabilities_t& current);

}  // namespace edgeflow::runtime
