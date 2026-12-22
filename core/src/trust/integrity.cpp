#include "trust/integrity.h"

#include "model/sha256.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>

namespace edgeflow::trust {

namespace {

ef_status_t fail(std::string* error, ef_status_t status, const char* message) {
    if (error != nullptr) *error = message;
    return status;
}

}  // namespace

ef_status_t verify_file_integrity(
    const std::string& path,
    std::uint64_t expected_size,
    const std::string& expected_sha256,
    ef_integrity_result_t* out_result,
    std::string* error) {
    if (out_result == nullptr) return fail(error, EF_INVALID_ARGUMENT, "integrity result is null");
    if (!edgeflow::model::is_sha256_hex(expected_sha256)) {
        return fail(error, EF_INVALID_ARGUMENT, "expected sha256 is malformed");
    }
    std::memset(out_result, 0, sizeof(*out_result));
    out_result->struct_size = sizeof(*out_result);
    out_result->struct_version = EF_INTEGRITY_RESULT_VERSION;
    out_result->expected_size = expected_size;
    std::memcpy(out_result->expected_sha256, expected_sha256.c_str(), EF_MODEL_DIGEST_HEX + 1);

    const int fd = ::open(path.c_str(), O_RDONLY | O_NOFOLLOW);
    if (fd < 0) {
        if (errno == ENOENT) return fail(error, EF_NOT_FOUND, "artifact file not found");
        return fail(error, EF_RUNTIME_ERROR, "cannot open artifact file");
    }
    struct stat info;
    if (::fstat(fd, &info) != 0 || !S_ISREG(info.st_mode)) {
        ::close(fd);
        return fail(error, EF_RUNTIME_ERROR, "artifact path is not a regular file");
    }
    edgeflow::model::Sha256 hasher;
    char buffer[65536];
    std::uint64_t total = 0;
    while (true) {
        const ssize_t got = ::read(fd, buffer, sizeof buffer);
        if (got < 0) {
            if (errno == EINTR) continue;
            ::close(fd);
            return fail(error, EF_RUNTIME_ERROR, "failed to read artifact file");
        }
        if (got == 0) break;
        hasher.update(buffer, static_cast<std::size_t>(got));
        total += static_cast<std::uint64_t>(got);
    }
    ::close(fd);
    const std::string actual_sha = hasher.hex_digest();
    out_result->actual_size = total;
    std::memcpy(out_result->actual_sha256, actual_sha.c_str(), EF_MODEL_DIGEST_HEX + 1);
    out_result->verified =
        (total == expected_size && actual_sha == expected_sha256) ? 1u : 0u;
    return EF_OK;
}

}  // namespace edgeflow::trust
