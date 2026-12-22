#include "trust/archive.h"

#include "model/sha256.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <map>
#include <set>

namespace edgeflow::trust {

namespace fs = std::filesystem;

namespace {

std::atomic<std::uint64_t> g_nonce{1};

struct Entry {
    std::string path;
    std::uint64_t size = 0;
    std::uint64_t data_offset = 0;
};

ef_status_t fail(std::string* error, ef_status_t status, const std::string& message) {
    if (error != nullptr) *error = message;
    return status;
}

bool read_exact(int fd, std::uint64_t offset, void* buffer, std::size_t size) {
    auto* bytes = static_cast<std::uint8_t*>(buffer);
    std::size_t done = 0;
    while (done < size) {
        const ssize_t got = ::pread(fd, bytes + done, size - done,
                                    static_cast<off_t>(offset + done));
        if (got < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (got == 0) return false;
        done += static_cast<std::size_t>(got);
    }
    return true;
}

bool write_all(int fd, const char* data, std::size_t size) {
    std::size_t done = 0;
    while (done < size) {
        const ssize_t n = ::write(fd, data + done, size - done);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        done += static_cast<std::size_t>(n);
    }
    return true;
}

bool parse_octal(const std::uint8_t* field, std::size_t length, std::uint64_t* out) {
    std::size_t index = 0;
    while (index < length && (field[index] == ' ' || field[index] == '\0')) ++index;
    if (index >= length) return false;
    std::uint64_t value = 0;
    bool saw_digit = false;
    for (; index < length; ++index) {
        const std::uint8_t c = field[index];
        if (c >= '0' && c <= '7') {
            saw_digit = true;
            if (value > (~static_cast<std::uint64_t>(0) >> 3)) return false;
            value = (value << 3) | static_cast<std::uint64_t>(c - '0');
        } else if (c == ' ' || c == '\0') {
            for (std::size_t rest = index; rest < length; ++rest) {
                if (field[rest] != ' ' && field[rest] != '\0') return false;
            }
            break;
        } else {
            return false;
        }
    }
    if (!saw_digit) return false;
    *out = value;
    return true;
}

bool parse_string_field(const std::uint8_t* field, std::size_t length, std::string* out) {
    std::size_t index = 0;
    while (index < length && field[index] != '\0') {
        if (field[index] == 0 || field[index] >= 0x80) return false;
        ++index;
    }
    for (std::size_t rest = index; rest < length; ++rest) {
        if (field[rest] != '\0') return false; // non-zero padding is malformed
    }
    out->assign(reinterpret_cast<const char*>(field), index);
    return true;
}

bool valid_bundle_path(const std::string& path, const ArchiveLimits& limits) {
    if (path.empty() || path.size() > limits.max_path_length) return false;
    if (path.front() == '/' || path.back() == '/') return false;
    if (path.find('\\') != std::string::npos || path.find(':') != std::string::npos) return false;
    if (path.find('\0') != std::string::npos) return false;
    std::uint32_t depth = 0;
    std::size_t start = 0;
    static const char* reserved[] = {"CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3",
                                     "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
                                     "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6",
                                     "LPT7", "LPT8", "LPT9"};
    while (true) {
        const std::size_t slash = path.find('/', start);
        const std::string segment = slash == std::string::npos ? path.substr(start)
                                                               : path.substr(start, slash - start);
        if (segment.empty() || segment == "." || segment == "..") return false;
        for (char c : segment) {
            const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                            (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
            if (!ok) return false;
        }
        std::string upper;
        for (char c : segment) {
            if (c >= 'a' && c <= 'z') upper.push_back(static_cast<char>(c - 'a' + 'A'));
            else upper.push_back(c);
        }
        const std::string base = upper.substr(0, upper.find('.'));
        for (const char* name : reserved) {
            if (base == name) return false;
        }
        ++depth;
        if (depth > limits.max_depth) return false;
        if (slash == std::string::npos) break;
        start = slash + 1;
    }
    return true;
}

bool all_zero_block(const std::uint8_t* block) {
    for (std::size_t i = 0; i < 512; ++i) {
        if (block[i] != 0) return false;
    }
    return true;
}

struct StagingGuard {
    std::string dir;
    bool active = false;
    ~StagingGuard() {
        if (active && !dir.empty()) {
            std::error_code ec;
            fs::remove_all(dir, ec);
        }
    }
};

}  // namespace

ef_status_t extract_tar_bundle(
    const std::string& archive_path,
    const std::string& staging_parent,
    const std::vector<ExpectedFile>& expected,
    Extraction* out,
    std::string* error,
    const ArchiveLimits& limits) {
    if (out == nullptr) return fail(error, EF_INVALID_ARGUMENT, "extraction output is null");
    if (expected.empty()) return fail(error, EF_INVALID_ARGUMENT, "expected inventory is empty");

    std::map<std::string, ExpectedFile> expected_by_path;
    for (const ExpectedFile& file : expected) {
        if (!valid_bundle_path(file.path, limits)) {
            return fail(error, EF_ARCHIVE_REJECTED, "expected inventory path is invalid");
        }
        if (file.size == 0 || file.size > limits.max_entry_bytes ||
            !edgeflow::model::is_sha256_hex(file.sha256)) {
            return fail(error, EF_ARCHIVE_REJECTED, "expected inventory entry is invalid");
        }
        if (!expected_by_path.emplace(file.path, file).second) {
            return fail(error, EF_ARCHIVE_REJECTED, "duplicate expected inventory path");
        }
    }

    const int archive_fd = ::open(archive_path.c_str(), O_RDONLY | O_NOFOLLOW);
    if (archive_fd < 0) {
        if (errno == ENOENT) return fail(error, EF_NOT_FOUND, "bundle archive not found");
        return fail(error, EF_ARCHIVE_REJECTED, "cannot open bundle archive");
    }
    struct stat archive_info;
    if (::fstat(archive_fd, &archive_info) != 0 || !S_ISREG(archive_info.st_mode)) {
        ::close(archive_fd);
        return fail(error, EF_ARCHIVE_REJECTED, "bundle archive is not a regular file");
    }
    const std::uint64_t archive_size = static_cast<std::uint64_t>(archive_info.st_size);
    if (archive_size < 512) {
        ::close(archive_fd);
        return fail(error, EF_ARCHIVE_REJECTED, "bundle archive is malformed or truncated");
    }

    // ---- Preflight pass: parse and validate every header before any write ----
    std::vector<Entry> entries;
    std::set<std::string> seen_paths;
    std::uint64_t offset = 0;
    std::uint64_t total_bytes = 0;
    bool ended = false;
    while (offset < archive_size) {
        if (archive_size - offset < 512) {
            ::close(archive_fd);
            return fail(error, EF_ARCHIVE_REJECTED, "bundle archive has a truncated header");
        }
        std::uint8_t header[512];
        if (!read_exact(archive_fd, offset, header, sizeof header)) {
            ::close(archive_fd);
            return fail(error, EF_ARCHIVE_REJECTED, "cannot read bundle header");
        }
        if (all_zero_block(header)) {
            // End marker: trailing bytes must all be zero.
            std::uint8_t zeros[512];
            std::uint64_t tail = offset + 512;
            while (tail < archive_size) {
                const std::size_t chunk = (archive_size - tail < sizeof zeros)
                                              ? static_cast<std::size_t>(archive_size - tail)
                                              : sizeof zeros;
                if (!read_exact(archive_fd, tail, zeros, chunk)) {
                    ::close(archive_fd);
                    return fail(error, EF_ARCHIVE_REJECTED, "cannot read bundle trailer");
                }
                for (std::size_t i = 0; i < chunk; ++i) {
                    if (zeros[i] != 0) {
                        ::close(archive_fd);
                        return fail(error, EF_ARCHIVE_REJECTED,
                                    "non-zero bytes after bundle end marker");
                    }
                }
                tail += chunk;
            }
            ended = true;
            offset = archive_size;
            break;
        }
        if (entries.size() >= limits.max_entries) {
            ::close(archive_fd);
            return fail(error, EF_ARCHIVE_REJECTED, "bundle exceeds maximum entry count");
        }
        // Checksum: sum of all header bytes with the checksum field as spaces.
        std::uint64_t stored_checksum = 0;
        if (!parse_octal(header + 148, 8, &stored_checksum)) {
            ::close(archive_fd);
            return fail(error, EF_ARCHIVE_REJECTED, "bundle header checksum is malformed");
        }
        std::uint64_t computed_checksum = 0;
        for (std::size_t i = 0; i < 512; ++i) {
            const std::uint8_t byte = (i >= 148 && i < 156) ? static_cast<std::uint8_t>(' ')
                                                            : header[i];
            computed_checksum += byte;
        }
        if (computed_checksum != stored_checksum) {
            ::close(archive_fd);
            return fail(error, EF_ARCHIVE_REJECTED, "bundle header checksum mismatch");
        }
        if (std::memcmp(header + 257, "ustar", 5) != 0 || header[262] != '\0' ||
            header[263] != '0' || header[264] != '0') {
            ::close(archive_fd);
            return fail(error, EF_ARCHIVE_REJECTED, "unrecognized bundle archive format");
        }
        const std::uint8_t type = header[156];
        if (type != '0' && type != '\0') {
            ::close(archive_fd);
            return fail(error, EF_ARCHIVE_REJECTED,
                        "bundle contains an unsupported entry type (links/devices/directories rejected)");
        }
        std::string name;
        std::string prefix;
        if (!parse_string_field(header, 100, &name) ||
            !parse_string_field(header + 345, 155, &prefix)) {
            ::close(archive_fd);
            return fail(error, EF_ARCHIVE_REJECTED, "bundle entry name field is malformed");
        }
        std::string path = prefix.empty() ? name : (prefix + "/" + name);
        if (!valid_bundle_path(path, limits)) {
            ::close(archive_fd);
            return fail(error, EF_ARCHIVE_REJECTED, "bundle entry path is unsafe or malformed");
        }
        if (!seen_paths.insert(path).second) {
            ::close(archive_fd);
            return fail(error, EF_ARCHIVE_REJECTED, "bundle contains a duplicate normalized path");
        }
        std::uint64_t size = 0;
        if (!parse_octal(header + 124, 12, &size) || size > limits.max_entry_bytes) {
            ::close(archive_fd);
            return fail(error, EF_ARCHIVE_REJECTED, "bundle entry size is malformed or exceeds limit");
        }
        if (size > limits.max_total_bytes - total_bytes) {
            ::close(archive_fd);
            return fail(error, EF_ARCHIVE_REJECTED,
                        "bundle expanded size exceeds the total limit");
        }
        total_bytes += size;
        const std::uint64_t padded = ((size + 511) / 512) * 512;
        const std::uint64_t data_offset = offset + 512;
        if (padded > archive_size || data_offset > archive_size - padded) {
            ::close(archive_fd);
            return fail(error, EF_ARCHIVE_REJECTED, "bundle archive is truncated");
        }
        entries.push_back(Entry{path, size, data_offset});
        offset = data_offset + padded;
    }
    if (!ended && offset != archive_size) {
        ::close(archive_fd);
        return fail(error, EF_ARCHIVE_REJECTED, "bundle archive is malformed");
    }
    if (entries.empty()) {
        ::close(archive_fd);
        return fail(error, EF_ARCHIVE_REJECTED, "bundle archive contains no files");
    }
    if (entries.size() != expected_by_path.size()) {
        ::close(archive_fd);
        return fail(error, EF_ARCHIVE_REJECTED,
                    "bundle inventory does not match the manifest artifact list");
    }
    for (const Entry& entry : entries) {
        const auto expected_it = expected_by_path.find(entry.path);
        if (expected_it == expected_by_path.end() || expected_it->second.size != entry.size) {
            ::close(archive_fd);
            return fail(error, EF_ARCHIVE_REJECTED,
                        "bundle inventory does not match the manifest artifact list");
        }
    }

    // ---- Extraction pass: private staging dir, safe openat, hash while write ----
    std::error_code ec;
    fs::create_directories(staging_parent, ec);
    if (ec) {
        ::close(archive_fd);
        return fail(error, EF_ARCHIVE_REJECTED, "cannot create bundle staging parent");
    }
    std::string template_path =
        (fs::path(staging_parent) / ("bundle-" + std::to_string(static_cast<long long>(::getpid())) +
                                     "-" + std::to_string(g_nonce.fetch_add(1)) + "-XXXXXX"))
            .string();
    std::vector<char> template_buffer(template_path.begin(), template_path.end());
    template_buffer.push_back('\0');
    if (::mkdtemp(template_buffer.data()) == nullptr) {
        ::close(archive_fd);
        return fail(error, EF_ARCHIVE_REJECTED, "cannot create private staging directory");
    }
    const std::string staging_dir(template_buffer.data());
    StagingGuard guard;
    guard.dir = staging_dir;
    guard.active = true;
    ::chmod(staging_dir.c_str(), 0700);

    Extraction result;
    result.staging_dir = staging_dir;
    const int root_fd = ::open(staging_dir.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (root_fd < 0) {
        ::close(archive_fd);
        return fail(error, EF_ARCHIVE_REJECTED, "cannot open private staging directory");
    }

    bool ok = true;
    ef_status_t failure = EF_ARCHIVE_REJECTED;
    std::string failure_message;
    for (const Entry& entry : entries) {
        int current_fd = ::dup(root_fd);
        if (current_fd < 0) {
            ok = false;
            break;
        }
        std::vector<std::string> segments;
        std::size_t start = 0;
        while (true) {
            const std::size_t slash = entry.path.find('/', start);
            if (slash == std::string::npos) {
                segments.push_back(entry.path.substr(start));
                break;
            }
            segments.push_back(entry.path.substr(start, slash - start));
            start = slash + 1;
        }
        int parent_fd = current_fd;
        for (std::size_t index = 0; index + 1 < segments.size(); ++index) {
            const std::string& segment = segments[index];
            if (::mkdirat(parent_fd, segment.c_str(), 0700) != 0 && errno != EEXIST) {
                ok = false;
                failure_message = "cannot create bundle subdirectory";
                break;
            }
            const int next_fd = ::openat(parent_fd, segment.c_str(),
                                         O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
            ::close(parent_fd);
            parent_fd = next_fd;
            if (parent_fd < 0) {
                ok = false;
                failure_message = "bundle subdirectory is not a safe directory";
                break;
            }
        }
        if (!ok) {
            if (parent_fd >= 0) ::close(parent_fd);
            break;
        }
        const int out_fd = ::openat(parent_fd, segments.back().c_str(),
                                    O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
        ::close(parent_fd);
        if (out_fd < 0) {
            ok = false;
            failure_message = "cannot create bundle file safely";
            break;
        }
        struct stat out_info;
        if (::fstat(out_fd, &out_info) != 0 || !S_ISREG(out_info.st_mode) ||
            out_info.st_nlink != 1) {
            ::close(out_fd);
            ok = false;
            failure_message = "bundle file identity check failed";
            break;
        }
        edgeflow::model::Sha256 hasher;
        std::uint64_t remaining = entry.size;
        std::uint64_t read_offset = entry.data_offset;
        char buffer[65536];
        while (remaining > 0) {
            const std::size_t chunk = remaining < sizeof buffer
                                          ? static_cast<std::size_t>(remaining)
                                          : sizeof buffer;
            if (!read_exact(archive_fd, read_offset, buffer, chunk)) {
                ok = false;
                failure_message = "bundle data is truncated";
                break;
            }
            hasher.update(buffer, chunk);
            if (!write_all(out_fd, buffer, chunk)) {
                ok = false;
                failure = EF_RUNTIME_ERROR;
                failure_message = "cannot write extracted bundle file";
                break;
            }
            read_offset += chunk;
            remaining -= chunk;
        }
        if (!ok) {
            ::close(out_fd);
            break;
        }
        if (::fsync(out_fd) != 0) {
            ::close(out_fd);
            ok = false;
            failure = EF_RUNTIME_ERROR;
            failure_message = "cannot flush extracted bundle file";
            break;
        }
        ::close(out_fd);
        const std::string digest = hasher.hex_digest();
        if (digest != expected_by_path.at(entry.path).sha256) {
            ok = false;
            failure = EF_INTEGRITY;
            failure_message = "extracted bundle file digest does not match manifest";
            break;
        }
        result.files.push_back((fs::path(staging_dir) / entry.path).string());
    }
    ::close(root_fd);
    ::close(archive_fd);
    if (!ok) {
        guard.active = true; // destructor removes only this operation's staging dir
        return fail(error, failure, failure_message.empty() ? "bundle extraction failed"
                                                            : failure_message);
    }

    // Post-extraction inventory/size/digest verification, reopening without
    // following links.
    for (const ExpectedFile& expected_file : expected) {
        const std::string extracted = (fs::path(staging_dir) / expected_file.path).string();
        const int fd = ::open(extracted.c_str(), O_RDONLY | O_NOFOLLOW);
        if (fd < 0) {
            return fail(error, EF_ARCHIVE_REJECTED, "extracted bundle file is missing");
        }
        struct stat info;
        if (::fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) ||
            static_cast<std::uint64_t>(info.st_size) != expected_file.size) {
            ::close(fd);
            return fail(error, EF_ARCHIVE_REJECTED, "extracted bundle file size is wrong");
        }
        edgeflow::model::Sha256 hasher;
        char buffer[65536];
        while (true) {
            const ssize_t got = ::read(fd, buffer, sizeof buffer);
            if (got < 0) {
                if (errno == EINTR) continue;
                ::close(fd);
                return fail(error, EF_RUNTIME_ERROR, "cannot read extracted bundle file");
            }
            if (got == 0) break;
            hasher.update(buffer, static_cast<std::size_t>(got));
        }
        ::close(fd);
        if (hasher.hex_digest() != expected_file.sha256) {
            return fail(error, EF_INTEGRITY, "extracted bundle file digest mismatch");
        }
    }
    guard.active = false; // caller owns staging dir and must remove it
    *out = std::move(result);
    return EF_OK;
}

}  // namespace edgeflow::trust
