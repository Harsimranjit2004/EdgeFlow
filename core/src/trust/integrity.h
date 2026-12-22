#pragma once

#include <edgeflow/ef_trust.h>

#include <cstdint>
#include <string>

namespace edgeflow::trust {

// Streaming exact-size + SHA-256 file verification with a fixed 64 KiB buffer.
ef_status_t verify_file_integrity(
    const std::string& path,
    std::uint64_t expected_size,
    const std::string& expected_sha256,
    ef_integrity_result_t* out_result,
    std::string* error);

}  // namespace edgeflow::trust
