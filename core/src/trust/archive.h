#pragma once

#include <edgeflow/ef_trust.h>

#include <cstdint>
#include <string>
#include <vector>

namespace edgeflow::trust {

struct ArchiveLimits {
    std::uint32_t max_entries = EF_BUNDLE_MAX_ENTRIES;
    std::uint64_t max_entry_bytes = EF_BUNDLE_MAX_ENTRY_BYTES;
    std::uint64_t max_total_bytes = EF_BUNDLE_MAX_TOTAL_BYTES;
    std::uint32_t max_path_length = EF_BUNDLE_MAX_PATH_LENGTH;
    std::uint32_t max_depth = EF_BUNDLE_MAX_DEPTH;
};

struct ExpectedFile {
    std::string path;
    std::uint64_t size = 0;
    std::string sha256;
};

struct Extraction {
    std::string staging_dir;
    std::vector<std::string> files; // extracted absolute paths
};

// Hardened uncompressed POSIX ustar TAR bundle extraction.
//
// Preflight validates every header before any write: checksum, regular-file
// type only (links/devices/directories rejected), normalized relative paths
// (no absolute/traversal/empty segments/backslash/colon/reserved names),
// entry/count/size/total/path/depth limits, duplicates, truncation, and exact
// inventory match against `expected`. Extraction writes into a private 0700
// staging directory with openat(O_CREAT|O_EXCL|O_NOFOLLOW), enforces the
// declared byte count, hashes while writing, verifies every extracted file's
// size+SHA-256 after extraction, and removes only its own staging directory on
// failure. Compressed archives are not accepted in this slice (ADR-0019).
ef_status_t extract_tar_bundle(
    const std::string& archive_path,
    const std::string& staging_parent,
    const std::vector<ExpectedFile>& expected,
    Extraction* out,
    std::string* error,
    const ArchiveLimits& limits = ArchiveLimits{});

}  // namespace edgeflow::trust
