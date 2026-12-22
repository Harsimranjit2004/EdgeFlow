#pragma once

#include <edgeflow/ef_model.h>

#include <cstdint>
#include <string>
#include <vector>

namespace edgeflow::model {

struct ArtifactData {
    std::string path;
    std::uint64_t size_bytes = 0;
    std::string sha256;
};

struct TensorContractData {
    std::int32_t dtype = 0;
    std::uint32_t rank = 0;
    std::uint32_t dimensions[EF_MAX_TENSOR_RANK] = {};
};

struct ManifestData {
    std::string model_id;
    std::int64_t version = 0;
    std::string variant;
    std::string precision;
    std::string backend;
    std::string quality;
    std::string license;
    std::string sbom_ref;
    std::vector<ArtifactData> artifacts;
    TensorContractData input;
    TensorContractData output;
    std::string format;
    std::uint32_t min_abi_version = 0;
    std::uint32_t min_runtime_major = 0;
    std::uint32_t min_runtime_minor = 0;
    std::uint32_t min_runtime_patch = 0;
    std::string runtime_id;
    std::string required_precision;
    std::string required_backend;
    std::vector<std::string> required_ops;
    std::uint64_t required_capabilities = 0;
    std::string digest; // lowercase SHA-256 hex of canonical bytes
};

// Validates a public manifest (struct versions, schema, bounds, charsets,
// duplicate paths, contract shapes, unknown capability bits) and normalizes it:
// artifacts sort by path, required_ops sort + dedup.
ef_status_t manifest_from_public(
    const ef_model_manifest_t* manifest,
    ManifestData* out,
    std::string* error);

// Deterministic canonical byte serialization (ADR-0018).
std::string canonical_manifest_bytes(const ManifestData& data);

// Canonical SHA-256 digest hex of the manifest bytes.
std::string manifest_digest_hex(const ManifestData& data);

// Strict parser for canonical bytes previously written by EdgeFlow. Rejects
// unknown keys, wrong order, malformed values and non-canonical input.
ef_status_t parse_canonical_manifest(
    const std::string& bytes,
    ManifestData* out,
    std::string* error);

bool tensor_contracts_equal(
    const TensorContractData& left,
    const TensorContractData& right);

}  // namespace edgeflow::model
