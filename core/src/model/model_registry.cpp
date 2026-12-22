#include "model/model_registry.h"

#include "model/sha256.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>

namespace edgeflow::model {

namespace fs = std::filesystem;

namespace {

std::atomic<std::uint64_t> g_nonce{1};

ef_status_t fail(std::string* error, ef_status_t status, const std::string& message) {
    if (error != nullptr) *error = message;
    return status;
}

std::string nonce() {
    return std::to_string(static_cast<long long>(::getpid())) + "-" +
           std::to_string(g_nonce.fetch_add(1));
}

bool write_all(int fd, const char* data, std::size_t size) {
    std::size_t written = 0;
    while (written < size) {
        const ssize_t n = ::write(fd, data + written, size - written);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        written += static_cast<std::size_t>(n);
    }
    return true;
}

bool fsync_dir(const std::string& path) {
    const int fd = ::open(path.c_str(), O_RDONLY);
    if (fd < 0) return false;
    const bool ok = ::fsync(fd) == 0;
    ::close(fd);
    return ok;
}

bool write_file_atomic(const std::string& path, const std::string& content, std::string* error) {
    const std::string temp = path + ".tmp." + nonce();
    const int fd = ::open(temp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        fail(error, EF_INTERNAL_ERROR, "cannot create temporary metadata file");
        return false;
    }
    bool ok = write_all(fd, content.data(), content.size());
    if (ok) ok = ::fsync(fd) == 0;
    if (::close(fd) != 0) ok = false;
    if (!ok) {
        ::unlink(temp.c_str());
        fail(error, EF_INTERNAL_ERROR, "cannot write metadata file");
        return false;
    }
    if (::rename(temp.c_str(), path.c_str()) != 0) {
        ::unlink(temp.c_str());
        fail(error, EF_INTERNAL_ERROR, "cannot commit metadata file");
        return false;
    }
    fsync_dir(fs::path(path).parent_path().string());
    return true;
}

bool read_text_file(const std::string& path, std::string* out) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream.is_open()) return false;
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    if (!stream.good() && !stream.eof()) return false;
    *out = buffer.str();
    return true;
}

std::uint64_t tensor_elements(const TensorContractData& contract) {
    std::uint64_t elements = 1;
    for (std::uint32_t i = 0; i < contract.rank && i < EF_MAX_TENSOR_RANK; ++i) {
        elements *= contract.dimensions[i];
    }
    return elements;
}

void copy_cstr(char* destination, std::size_t capacity, const std::string& source) {
    if (capacity == 0) return;
    const std::size_t length = source.size() < capacity - 1 ? source.size() : capacity - 1;
    std::memcpy(destination, source.data(), length);
    destination[length] = '\0';
}

bool parse_u64_token(const std::string& text, std::uint64_t* out) {
    if (text.empty() || text.size() > 20) return false;
    std::uint64_t value = 0;
    for (char c : text) {
        if (c < '0' || c > '9') return false;
        const std::uint64_t digit = static_cast<std::uint64_t>(c - '0');
        if (value > (std::numeric_limits<std::uint64_t>::max() - digit) / 10) return false;
        value = value * 10 + digit;
    }
    *out = value;
    return true;
}

bool parse_i64_token(const std::string& text, std::int64_t* out) {
    if (text.empty()) return false;
    std::string digits = text;
    const bool negative = text[0] == '-';
    if (negative) digits = text.substr(1);
    std::uint64_t value = 0;
    if (!parse_u64_token(digits, &value) ||
        value > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
        return false;
    }
    *out = negative ? -static_cast<std::int64_t>(value) : static_cast<std::int64_t>(value);
    return true;
}

std::vector<std::string> split_single_space(const std::string& line) {
    std::vector<std::string> tokens;
    std::size_t start = 0;
    while (true) {
        const std::size_t space = line.find(' ', start);
        if (space == std::string::npos) {
            tokens.push_back(line.substr(start));
            break;
        }
        tokens.push_back(line.substr(start, space - start));
        start = space + 1;
    }
    return tokens;
}

std::string optional_token(const std::string& value) {
    return value.empty() ? "-" : value;
}

std::string decode_token(const std::string& value) {
    return value == "-" ? std::string() : value;
}

bool safe_source_ref(const std::string& value) {
    if (value.empty() || value.size() > EF_MODEL_REF_MAX) return false;
    for (char c : value) {
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                        (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-' ||
                        c == ':' || c == '/' || c == '@' || c == '+';
        if (!ok) return false;
    }
    return true;
}

bool valid_snapshot_contract(const ef_model_tensor_contract_t& contract) {
    if (contract.struct_size < sizeof(ef_model_tensor_contract_t)) return false;
    if (contract.struct_version != EF_MODEL_TENSOR_CONTRACT_VERSION) return false;
    if (contract.flags != 0) return false;
    if (contract.dtype < EF_DTYPE_FLOAT32 || contract.dtype > EF_DTYPE_BOOL) return false;
    if (contract.rank == 0 || contract.rank > EF_MAX_TENSOR_RANK) return false;
    std::uint64_t elements = 1;
    for (std::uint32_t i = 0; i < contract.rank; ++i) {
        if (contract.dimensions[i] == 0) return false;
        if (elements > (1ull << 40) / contract.dimensions[i]) return false;
        elements *= contract.dimensions[i];
    }
    return true;
}

ef_status_t validate_snapshot(const ef_capability_snapshot_t* snapshot, std::string* error) {
    if (snapshot == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, "capability snapshot is null");
    }
    if (snapshot->struct_size < sizeof(ef_capability_snapshot_t)) {
        return fail(error, EF_INVALID_ARGUMENT, "capability snapshot struct_size is too small");
    }
    if (snapshot->struct_version != EF_MODEL_CAPABILITY_SNAPSHOT_VERSION) {
        return fail(error, EF_NOT_SUPPORTED, "unsupported capability snapshot struct_version");
    }
    if (snapshot->flags != 0) {
        return fail(error, EF_INVALID_ARGUMENT, "unknown critical capability snapshot flag set");
    }
    if (snapshot->runtime_id == nullptr || snapshot->runtime_id[0] == '\0' ||
        snapshot->runtime_abi_version == 0) {
        return fail(error, EF_INVALID_ARGUMENT, "capability snapshot lacks runtime identity facts");
    }
    if (snapshot->supported_format_count > EF_MODEL_MAX_SNAPSHOT_FORMATS ||
        snapshot->supported_precision_count > EF_MODEL_MAX_SNAPSHOT_PRECISIONS ||
        snapshot->supported_op_count > EF_MODEL_MAX_SNAPSHOT_OPS) {
        return fail(error, EF_INVALID_ARGUMENT, "capability snapshot list count is out of range");
    }
    for (std::uint32_t i = 0; i < snapshot->supported_format_count; ++i) {
        if (snapshot->supported_formats[i] == nullptr) {
            return fail(error, EF_INVALID_ARGUMENT, "capability snapshot format entry is null");
        }
    }
    for (std::uint32_t i = 0; i < snapshot->supported_precision_count; ++i) {
        if (snapshot->supported_precisions[i] == nullptr) {
            return fail(error, EF_INVALID_ARGUMENT, "capability snapshot precision entry is null");
        }
    }
    for (std::uint32_t i = 0; i < snapshot->supported_op_count; ++i) {
        if (snapshot->supported_ops[i] == nullptr) {
            return fail(error, EF_INVALID_ARGUMENT, "capability snapshot op entry is null");
        }
    }
    for (std::uint32_t i = 0; i < EF_MODEL_CAPABILITY_COUNT; ++i) {
        if (snapshot->capability_state[i] > EF_CAPABILITY_SUPPORTED) {
            return fail(error, EF_INVALID_ARGUMENT, "capability snapshot has invalid tri-state value");
        }
    }
    if (snapshot->confidence > 100) {
        return fail(error, EF_INVALID_ARGUMENT, "capability snapshot confidence is out of range");
    }
    if (snapshot->has_expected_io != 0) {
        if (!valid_snapshot_contract(snapshot->expected_input) ||
            !valid_snapshot_contract(snapshot->expected_output)) {
            return fail(error, EF_INVALID_ARGUMENT, "capability snapshot expected I/O contract is invalid");
        }
    }
    return EF_OK;
}

bool list_has(const char* const* items, std::uint32_t count, const std::string& value) {
    for (std::uint32_t i = 0; i < count; ++i) {
        if (value == items[i]) return true;
    }
    return false;
}

int backend_bit(const std::string& backend) {
    if (backend == "cpu") return 0;
    if (backend == "gpu") return 1;
    if (backend == "nnapi") return 2;
    if (backend == "coreml") return 3;
    if (backend == "xnnpack") return 4;
    if (backend == "qnn") return 5;
    if (backend == "vulkan") return 6;
    return -1;
}

const char* reason_name(std::uint32_t bit) {
    switch (bit) {
        case 0: return "FORMAT_UNSUPPORTED";
        case 1: return "RUNTIME_MISMATCH";
        case 2: return "ABI_MISMATCH";
        case 3: return "VERSION_TOO_OLD";
        case 4: return "PRECISION_UNSUPPORTED";
        case 5: return "OPERATOR_UNSUPPORTED";
        case 6: return "CAPABILITY_UNSUPPORTED";
        case 7: return "CAPABILITY_UNKNOWN";
        case 8: return "IO_MISMATCH";
        case 9: return "METADATA_CORRUPT";
        default: return "UNKNOWN_REASON";
    }
}

void evaluate_compatibility(
    const ModelKey& key,
    const Record& record,
    const ef_capability_snapshot_t& snapshot,
    ef_model_compatibility_result_t* out) {
    std::memset(out, 0, sizeof(*out));
    out->struct_size = sizeof(*out);
    out->struct_version = EF_MODEL_COMPAT_RESULT_VERSION;
    copy_cstr(out->model_id, sizeof out->model_id, key.model_id);
    out->version = key.version;
    copy_cstr(out->variant, sizeof out->variant, key.variant);
    copy_cstr(out->manifest_digest, sizeof out->manifest_digest, record.manifest.digest);
    out->state = record.state;
    copy_cstr(out->source, sizeof out->source, snapshot.source != nullptr ? snapshot.source : "");
    out->confidence = snapshot.confidence;
    copy_cstr(out->precision, sizeof out->precision, record.manifest.precision);
    copy_cstr(out->backend, sizeof out->backend, record.manifest.backend);
    copy_cstr(out->quality, sizeof out->quality, record.manifest.quality);

    if (!record.manifest_loaded) {
        out->verdict = EF_MODEL_VERDICT_INCOMPATIBLE;
        out->reasons = EF_MODEL_REASON_METADATA_CORRUPT;
        copy_cstr(out->detail, sizeof out->detail, "manifest metadata is corrupt or missing");
        return;
    }

    std::uint32_t reasons = 0;
    bool hard_fail = false;
    bool probe_needed = false;
    const ManifestData& manifest = record.manifest;

    if (!list_has(snapshot.supported_formats, snapshot.supported_format_count, manifest.format)) {
        reasons |= EF_MODEL_REASON_FORMAT_UNSUPPORTED;
        hard_fail = true;
    }
    if (!manifest.runtime_id.empty() && manifest.runtime_id != snapshot.runtime_id) {
        reasons |= EF_MODEL_REASON_RUNTIME_MISMATCH;
        hard_fail = true;
    }
    if (manifest.min_abi_version > snapshot.runtime_abi_version) {
        reasons |= EF_MODEL_REASON_ABI_MISMATCH;
        hard_fail = true;
    }
    const bool runtime_too_old =
        snapshot.runtime_major < manifest.min_runtime_major ||
        (snapshot.runtime_major == manifest.min_runtime_major &&
         (snapshot.runtime_minor < manifest.min_runtime_minor ||
          (snapshot.runtime_minor == manifest.min_runtime_minor &&
           snapshot.runtime_patch < manifest.min_runtime_patch)));
    if (runtime_too_old) {
        reasons |= EF_MODEL_REASON_VERSION_TOO_OLD;
        hard_fail = true;
    }
    if (!list_has(snapshot.supported_precisions, snapshot.supported_precision_count,
                  manifest.required_precision)) {
        reasons |= EF_MODEL_REASON_PRECISION_UNSUPPORTED;
        hard_fail = true;
    }
    for (const std::string& op : manifest.required_ops) {
        if (!list_has(snapshot.supported_ops, snapshot.supported_op_count, op)) {
            reasons |= EF_MODEL_REASON_OPERATOR_UNSUPPORTED;
            hard_fail = true;
        }
    }

    auto check_capability_bit = [&](int bit) {
        if (bit < 0 || bit >= EF_MODEL_CAPABILITY_COUNT) return;
        const std::uint8_t state = snapshot.capability_state[bit];
        if (state == EF_CAPABILITY_UNSUPPORTED) {
            reasons |= EF_MODEL_REASON_CAPABILITY_UNSUPPORTED;
            hard_fail = true;
        } else if (state == EF_CAPABILITY_UNKNOWN) {
            reasons |= EF_MODEL_REASON_CAPABILITY_UNKNOWN;
            probe_needed = true;
        }
    };
    for (int bit = 0; bit < EF_MODEL_CAPABILITY_COUNT; ++bit) {
        if ((manifest.required_capabilities & (1ull << bit)) != 0) check_capability_bit(bit);
    }
    if (!manifest.required_backend.empty()) {
        const int bit = backend_bit(manifest.required_backend);
        if (bit < 0) {
            reasons |= EF_MODEL_REASON_CAPABILITY_UNKNOWN;
            probe_needed = true;
        } else {
            check_capability_bit(bit);
        }
    }

    if (snapshot.has_expected_io != 0) {
        TensorContractData expected_input;
        expected_input.dtype = snapshot.expected_input.dtype;
        expected_input.rank = snapshot.expected_input.rank;
        for (std::uint32_t i = 0; i < EF_MAX_TENSOR_RANK; ++i) {
            expected_input.dimensions[i] = snapshot.expected_input.dimensions[i];
        }
        TensorContractData expected_output;
        expected_output.dtype = snapshot.expected_output.dtype;
        expected_output.rank = snapshot.expected_output.rank;
        for (std::uint32_t i = 0; i < EF_MAX_TENSOR_RANK; ++i) {
            expected_output.dimensions[i] = snapshot.expected_output.dimensions[i];
        }
        if (!tensor_contracts_equal(expected_input, manifest.input) ||
            !tensor_contracts_equal(expected_output, manifest.output)) {
            reasons |= EF_MODEL_REASON_IO_MISMATCH;
            hard_fail = true;
        }
    }

    if (hard_fail) {
        out->verdict = EF_MODEL_VERDICT_INCOMPATIBLE;
    } else if (probe_needed) {
        out->verdict = EF_MODEL_VERDICT_PROBE_NEEDED;
    } else {
        out->verdict = EF_MODEL_VERDICT_COMPATIBLE;
    }
    out->reasons = reasons;

    std::string detail;
    if (out->verdict == EF_MODEL_VERDICT_COMPATIBLE) {
        detail = "compatible";
    } else if (out->verdict == EF_MODEL_VERDICT_PROBE_NEEDED) {
        detail = "probe needed:";
    } else {
        detail = "incompatible:";
    }
    if (reasons != 0) {
        bool first = true;
        for (std::uint32_t bit = 0; bit < 16; ++bit) {
            if ((reasons & (1u << bit)) != 0) {
                detail += first ? " " : ",";
                detail += reason_name(bit);
                first = false;
            }
        }
    }
    copy_cstr(out->detail, sizeof out->detail, detail);
}

}  // namespace

Transfer::~Transfer() {
    if (registry && !finished) {
        registry->abandon_transfer(*this);
    }
}

Lease::~Lease() {
    if (registry) {
        registry->release_lease(key);
    }
}

// ---------------------------------------------------------------------------
// Paths and persistence
// ---------------------------------------------------------------------------

std::string ModelRegistry::manifest_path(const std::string& digest) const {
    return (fs::path(root_) / "meta" / (digest + ".manifest")).string();
}

std::string ModelRegistry::blob_path(const std::string& sha) const {
    return (fs::path(root_) / "blobs" / sha).string();
}

std::string ModelRegistry::registry_meta_path() const {
    return (fs::path(root_) / "registry.meta").string();
}

std::string ModelRegistry::quarantine_path(const std::string& name) const {
    return (fs::path(root_) / "quarantine" / (name + "." + nonce())).string();
}

ef_status_t ModelRegistry::ensure_manifest_meta(const ManifestData& manifest, std::string* error) const {
    const std::string path = manifest_path(manifest.digest);
    std::error_code ec;
    if (fs::exists(path, ec)) return EF_OK;
    if (!write_file_atomic(path, canonical_manifest_bytes(manifest), error)) {
        return EF_INTERNAL_ERROR;
    }
    return EF_OK;
}

ef_status_t ModelRegistry::persist_locked(const RegistryData& data, std::string* error) const {
    std::ostringstream out;
    out << "EDGEFLOW-MODEL-REGISTRY 1\n";
    out << "quota=" << data.quota_bytes << "\n";
    out << "next_lru=" << data.next_lru << "\n";
    for (const auto& entry : data.records) {
        const ModelKey& key = entry.first;
        const Record& record = entry.second;
        out << "R " << record.state << ' ' << record.lru_rank << ' ' << key.model_id << ' '
            << key.version << ' ' << key.variant << ' ' << record.manifest.digest << ' '
            << (record.manifest_loaded ? 1 : 0) << ' ' << optional_token(record.source_ref) << "\n";
    }
    for (const auto& entry : data.active) {
        const ActivePointer& pointer = entry.second;
        out << "A " << entry.first.first << ' ' << entry.first.second << ' '
            << pointer.version << ' ' << pointer.generation << "\n";
    }
    if (!write_file_atomic(registry_meta_path(), out.str(), error)) {
        return EF_INTERNAL_ERROR;
    }
    return EF_OK;
}

ef_status_t ModelRegistry::load_locked(std::string* error) {
    data_ = RegistryData{};
    const std::string path = registry_meta_path();
    std::error_code ec;
    if (!fs::exists(path, ec)) return EF_OK;

    std::string content;
    if (!read_text_file(path, &content)) {
        return fail(error, EF_INVALID_ARGUMENT, "cannot read registry metadata");
    }
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start < content.size()) {
        const std::size_t newline = content.find('\n', start);
        if (newline == std::string::npos) {
            return fail(error, EF_INVALID_ARGUMENT, "registry metadata is not newline terminated");
        }
        lines.push_back(content.substr(start, newline - start));
        start = newline + 1;
    }
    if (lines.empty() || lines[0] != "EDGEFLOW-MODEL-REGISTRY 1") {
        return fail(error, EF_INVALID_ARGUMENT, "registry metadata header is invalid");
    }
    RegistryData loaded;
    bool saw_quota = false;
    bool saw_lru = false;
    for (std::size_t index = 1; index < lines.size(); ++index) {
        const std::string& line = lines[index];
        if (line.compare(0, 6, "quota=") == 0) {
            if (saw_quota || !parse_u64_token(line.substr(6), &loaded.quota_bytes)) {
                return fail(error, EF_INVALID_ARGUMENT, "corrupt quota in registry metadata");
            }
            saw_quota = true;
        } else if (line.compare(0, 9, "next_lru=") == 0) {
            if (saw_lru || !parse_u64_token(line.substr(9), &loaded.next_lru) || loaded.next_lru < 1) {
                return fail(error, EF_INVALID_ARGUMENT, "corrupt next_lru in registry metadata");
            }
            saw_lru = true;
        } else if (line.compare(0, 2, "R ") == 0) {
            const std::vector<std::string> tokens = split_single_space(line);
            if (tokens.size() != 9) {
                return fail(error, EF_INVALID_ARGUMENT, "corrupt record line in registry metadata");
            }
            std::uint64_t state = 0, lru = 0, loaded_flag = 0;
            std::int64_t version = 0;
            if (!parse_u64_token(tokens[1], &state) || state < 1 || state > 8 ||
                !parse_u64_token(tokens[2], &lru) || !parse_i64_token(tokens[4], &version) ||
                version < 1 || !parse_u64_token(tokens[7], &loaded_flag) || loaded_flag > 1 ||
                !is_sha256_hex(tokens[6]) || tokens[3].empty() || tokens[5].empty()) {
                return fail(error, EF_INVALID_ARGUMENT, "corrupt record values in registry metadata");
            }
            ModelKey key;
            key.model_id = tokens[3];
            key.version = version;
            key.variant = tokens[5];
            Record record;
            record.state = static_cast<ef_model_state_t>(state);
            record.lru_rank = lru;
            record.source_ref = decode_token(tokens[8]);
            record.manifest.model_id = key.model_id;
            record.manifest.version = key.version;
            record.manifest.variant = key.variant;
            record.manifest.digest = tokens[6];
            record.manifest_loaded = false;
            if (loaded_flag == 1) {
                std::string manifest_bytes;
                ManifestData manifest;
                std::string manifest_error;
                if (read_text_file(manifest_path(tokens[6]), &manifest_bytes) &&
                    parse_canonical_manifest(manifest_bytes, &manifest, &manifest_error) == EF_OK &&
                    manifest.digest == tokens[6] && manifest.model_id == key.model_id &&
                    manifest.version == key.version && manifest.variant == key.variant) {
                    record.manifest = manifest;
                    record.manifest_loaded = true;
                }
            }
            if (!record.manifest_loaded) {
                record.state = EF_MODEL_STATE_QUARANTINED;
            }
            if (loaded.records.find(key) != loaded.records.end()) {
                return fail(error, EF_INVALID_ARGUMENT, "duplicate record in registry metadata");
            }
            loaded.records.emplace(key, record);
        } else if (line.compare(0, 2, "A ") == 0) {
            const std::vector<std::string> tokens = split_single_space(line);
            if (tokens.size() != 5) {
                return fail(error, EF_INVALID_ARGUMENT, "corrupt active line in registry metadata");
            }
            std::uint64_t version = 0, generation = 0;
            if (!parse_u64_token(tokens[3], &version) || !parse_u64_token(tokens[4], &generation) ||
                tokens[1].empty() || tokens[2].empty() || generation > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
                return fail(error, EF_INVALID_ARGUMENT, "corrupt active values in registry metadata");
            }
            ActivePointer pointer;
            pointer.version = static_cast<std::int64_t>(version);
            pointer.generation = generation;
            loaded.active[std::make_pair(tokens[1], tokens[2])] = pointer;
        } else {
            return fail(error, EF_INVALID_ARGUMENT, "unknown line in registry metadata");
        }
    }
    if (!saw_quota || !saw_lru) {
        return fail(error, EF_INVALID_ARGUMENT, "registry metadata is incomplete");
    }
    data_ = std::move(loaded);
    return EF_OK;
}

ef_status_t ModelRegistry::create(
    const std::string& root,
    std::uint64_t quota_bytes,
    std::shared_ptr<ModelRegistry>* out,
    std::string* error) {
    if (out == nullptr) return fail(error, EF_INVALID_ARGUMENT, "registry output is null");
    *out = nullptr;
    if (root.empty()) return fail(error, EF_INVALID_ARGUMENT, "storage_root is empty");

    std::error_code ec;
    for (const char* sub : {"", "meta", "blobs", "staging", "quarantine"}) {
        const fs::path directory = sub[0] == '\0' ? fs::path(root) : fs::path(root) / sub;
        fs::create_directories(directory, ec);
        if (ec) return fail(error, EF_INTERNAL_ERROR, "cannot create storage directory");
    }
    auto registry = std::shared_ptr<ModelRegistry>(new ModelRegistry());
    registry->root_ = root;

    const ef_status_t loaded = registry->load_locked(error);
    if (loaded != EF_OK) {
        registry->corrupt_metadata_flag_ = true;
        registry->data_ = RegistryData{};
        std::error_code rename_ec;
        fs::rename(registry->registry_meta_path(),
                   registry->quarantine_path("registry.meta.corrupt"), rename_ec);
    }
    registry->data_.quota_bytes = quota_bytes;

    RegistryData next = registry->data_;
    ef_model_reconcile_report_t report;
    std::memset(&report, 0, sizeof report);
    const ef_status_t reconciled = registry->reconcile_locked(next, &report, error);
    if (reconciled != EF_OK) return reconciled;
    report.corrupt_metadata = registry->corrupt_metadata_flag_ ? 1u : 0u;
    const ef_status_t persisted = registry->persist_locked(next, error);
    if (persisted != EF_OK) return persisted;
    registry->data_ = std::move(next);
    registry->initial_report_ = report;
    *out = registry;
    return EF_OK;
}

void ModelRegistry::fill_record(const ModelKey& key, const Record& record, ef_model_record_t* out) const {
    std::memset(out, 0, sizeof(*out));
    out->struct_size = sizeof(ef_model_record_t);
    out->struct_version = EF_MODEL_RECORD_VERSION;
    copy_cstr(out->model_id, sizeof out->model_id, key.model_id);
    out->version = key.version;
    copy_cstr(out->variant, sizeof out->variant, key.variant);
    copy_cstr(out->manifest_digest, sizeof out->manifest_digest, record.manifest.digest);
    out->state = record.state;
    copy_cstr(out->precision, sizeof out->precision, record.manifest.precision);
    copy_cstr(out->backend, sizeof out->backend, record.manifest.backend);
    copy_cstr(out->quality, sizeof out->quality, record.manifest.quality);
    out->lru_rank = record.lru_rank;
    if (record.manifest_loaded && !record.manifest.artifacts.empty()) {
        out->artifact_count = static_cast<std::uint32_t>(record.manifest.artifacts.size());
        copy_cstr(out->artifact_sha256, sizeof out->artifact_sha256,
                  record.manifest.artifacts[0].sha256);
        std::uint64_t total = 0;
        for (const ArtifactData& artifact : record.manifest.artifacts) total += artifact.size_bytes;
        out->artifact_bytes = total;
    }
    const auto pointer_it = data_.active.find(std::make_pair(key.model_id, key.variant));
    if (pointer_it != data_.active.end() && pointer_it->second.version != 0 &&
        pointer_it->second.version == key.version) {
        out->active = 1;
        out->active_generation = pointer_it->second.generation;
    }
}

std::string ModelRegistry::staging_root() const {
    return (fs::path(root_) / "staging").string();
}

ef_status_t ModelRegistry::artifact_path(
    const std::string& model_id,
    std::int64_t version,
    const std::string& variant,
    std::string* out_path,
    std::string* out_sha256,
    std::uint64_t* out_size,
    std::string* error) const {
    if (out_path == nullptr) return fail(error, EF_INVALID_ARGUMENT, "artifact path output is null");
    std::lock_guard<std::mutex> lock(mutex_);
    const ModelKey key{model_id, version, variant};
    const auto it = data_.records.find(key);
    if (it == data_.records.end()) return fail(error, EF_NOT_FOUND, "model record not found");
    if (!it->second.manifest_loaded || it->second.manifest.artifacts.size() != 1) {
        return fail(error, EF_INVALID_STATE, "model metadata or artifact inventory is unavailable");
    }
    const ArtifactData& artifact = it->second.manifest.artifacts[0];
    const std::string path = blob_path(artifact.sha256);
    std::error_code ec;
    if (!fs::exists(path, ec) || !fs::is_regular_file(path, ec)) {
        return fail(error, EF_NOT_FOUND, "artifact blob is missing");
    }
    if (fs::file_size(path, ec) != artifact.size_bytes || ec) {
        return fail(error, EF_INTEGRITY, "artifact blob size does not match manifest");
    }
    *out_path = path;
    if (out_sha256 != nullptr) *out_sha256 = artifact.sha256;
    if (out_size != nullptr) *out_size = artifact.size_bytes;
    return EF_OK;
}

ef_status_t ModelRegistry::check_manifest_compatible(
    const ManifestData& manifest,
    const ef_capability_snapshot_t* snapshot,
    ef_model_compatibility_result_t* out_result,
    std::string* error) const {
    if (out_result == nullptr) return fail(error, EF_INVALID_ARGUMENT, "result output is null");
    const ef_status_t valid = validate_snapshot(snapshot, error);
    if (valid != EF_OK) return valid;
    const ModelKey key{manifest.model_id, manifest.version, manifest.variant};
    Record probe;
    probe.manifest = manifest;
    probe.manifest_loaded = true;
    probe.state = EF_MODEL_STATE_REGISTERED;
    evaluate_compatibility(key, probe, *snapshot, out_result);
    return EF_OK;
}

void ModelRegistry::export_record(
    const ModelKey& key,
    const Record& record,
    ef_model_record_t* out) const {
    std::lock_guard<std::mutex> lock(mutex_);
    fill_record(key, record, out);
}

ef_status_t ModelRegistry::register_locked(
    const ManifestData& manifest,
    Record* out_record,
    bool* created,
    std::string* error) {
    if (out_record == nullptr) return fail(error, EF_INVALID_ARGUMENT, "record output is null");
    if (created != nullptr) *created = false;
    ModelKey key{manifest.model_id, manifest.version, manifest.variant};
    const auto existing = data_.records.find(key);
    if (existing != data_.records.end()) {
        if (existing->second.manifest.digest != manifest.digest) {
            return fail(error, EF_CONFLICT,
                        "model identity already registered with a different manifest digest");
        }
        *out_record = existing->second;
        return EF_OK;
    }
    const ef_status_t meta_status = ensure_manifest_meta(manifest, error);
    if (meta_status != EF_OK) return meta_status;
    RegistryData next = data_;
    Record record;
    record.manifest = manifest;
    record.manifest_loaded = true;
    record.state = EF_MODEL_STATE_REGISTERED;
    record.lru_rank = next.next_lru++;
    next.records.emplace(key, record);
    const ef_status_t persisted = persist_locked(next, error);
    if (persisted != EF_OK) return persisted;
    data_ = std::move(next);
    if (created != nullptr) *created = true;
    *out_record = data_.records.at(key);
    return EF_OK;
}

ef_status_t ModelRegistry::register_manifest(
    const ManifestData& manifest,
    Record* out_record,
    bool* created,
    std::string* error) {
    std::lock_guard<std::mutex> lock(mutex_);
    return register_locked(manifest, out_record, created, error);
}

ef_status_t ModelRegistry::catalog_discover(
    const ManifestData& manifest,
    const std::string& source_ref,
    Record* out_record,
    std::string* error) {
    if (!safe_source_ref(source_ref)) {
        return fail(error, EF_INVALID_ARGUMENT, "catalogue source_ref is missing or invalid");
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (out_record == nullptr) return fail(error, EF_INVALID_ARGUMENT, "record output is null");
    ModelKey key{manifest.model_id, manifest.version, manifest.variant};
    const auto existing = data_.records.find(key);
    if (existing != data_.records.end()) {
        if (existing->second.manifest.digest != manifest.digest) {
            return fail(error, EF_CONFLICT,
                        "model identity already registered with a different manifest digest");
        }
        *out_record = existing->second;
        return EF_OK;
    }
    const ef_status_t meta_status = ensure_manifest_meta(manifest, error);
    if (meta_status != EF_OK) return meta_status;
    RegistryData next = data_;
    Record record;
    record.manifest = manifest;
    record.manifest_loaded = true;
    record.state = EF_MODEL_STATE_REMOTE_ONLY;
    record.lru_rank = next.next_lru++;
    record.source_ref = source_ref;
    next.records.emplace(key, record);
    const ef_status_t persisted = persist_locked(next, error);
    if (persisted != EF_OK) return persisted;
    data_ = std::move(next);
    *out_record = data_.records.at(key);
    return EF_OK;
}

ef_status_t ModelRegistry::lookup(
    const std::string& model_id,
    std::int64_t version,
    const std::string& variant,
    Record* out_record,
    std::string* error) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (out_record == nullptr) return fail(error, EF_INVALID_ARGUMENT, "record output is null");
    const ModelKey key{model_id, version, variant};
    const auto it = data_.records.find(key);
    if (it == data_.records.end()) {
        return fail(error, EF_NOT_FOUND, "model record not found");
    }
    *out_record = it->second;
    return EF_OK;
}

ef_status_t ModelRegistry::list(
    bool include_remote_only,
    std::size_t offset,
    std::size_t capacity,
    std::vector<Record>* out_records,
    std::size_t* out_total) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::size_t total = 0;
    for (const auto& entry : data_.records) {
        if (!include_remote_only && entry.second.state == EF_MODEL_STATE_REMOTE_ONLY) continue;
        ++total;
    }
    if (out_total != nullptr) *out_total = total;
    if (out_records != nullptr) {
        out_records->clear();
        if (capacity > 0) {
            std::size_t seen = 0;
            for (const auto& entry : data_.records) {
                if (!include_remote_only && entry.second.state == EF_MODEL_STATE_REMOTE_ONLY) continue;
                if (seen >= offset && out_records->size() < capacity) {
                    out_records->push_back(entry.second);
                }
                ++seen;
            }
        }
    }
    return EF_OK;
}

ef_status_t ModelRegistry::set_state_locked(
    const ModelKey& key,
    ef_model_state_t state,
    std::string* error) {
    RegistryData next = data_;
    const auto it = next.records.find(key);
    if (it == next.records.end()) return fail(error, EF_NOT_FOUND, "model record not found");
    it->second.state = state;
    const ef_status_t persisted = persist_locked(next, error);
    if (persisted != EF_OK) return persisted;
    data_ = std::move(next);
    return EF_OK;
}

std::set<std::string> ModelRegistry::referenced_blobs(const RegistryData& data, bool installed_only) const {
    std::set<std::string> blobs;
    for (const auto& entry : data.records) {
        const Record& record = entry.second;
        if (installed_only && record.state != EF_MODEL_STATE_INSTALLED) continue;
        if (!record.manifest_loaded) continue;
        for (const ArtifactData& artifact : record.manifest.artifacts) {
            blobs.insert(artifact.sha256);
        }
    }
    return blobs;
}

std::uint64_t ModelRegistry::unique_installed_bytes(const RegistryData& data) const {
    std::map<std::string, std::uint64_t> sizes;
    for (const auto& entry : data.records) {
        const Record& record = entry.second;
        if (record.state != EF_MODEL_STATE_INSTALLED || !record.manifest_loaded) continue;
        for (const ArtifactData& artifact : record.manifest.artifacts) {
            sizes[artifact.sha256] = artifact.size_bytes;
        }
    }
    std::uint64_t total = 0;
    for (const auto& entry : sizes) total += entry.second;
    return total;
}

ef_status_t ModelRegistry::verify_blob_locked(const Record& record, bool* intact) const {
    if (intact == nullptr) return EF_INVALID_ARGUMENT;
    *intact = false;
    if (!record.manifest_loaded || record.manifest.artifacts.empty()) return EF_OK;
    for (const ArtifactData& artifact : record.manifest.artifacts) {
        const std::string path = blob_path(artifact.sha256);
        std::error_code ec;
        if (!fs::exists(path, ec) || !fs::is_regular_file(path, ec)) return EF_OK;
        if (fs::file_size(path, ec) != artifact.size_bytes || ec) return EF_OK;
        std::string hex;
        if (!sha256_file(path, &hex, nullptr) || hex != artifact.sha256) return EF_OK;
    }
    *intact = true;
    return EF_OK;
}

bool ModelRegistry::record_pinned_locked(const ModelKey& key) const {
    const auto it = pins_.find(key);
    return it != pins_.end() && it->second > 0;
}

ef_status_t ModelRegistry::reconcile_locked(
    RegistryData& data,
    ef_model_reconcile_report_t* report,
    std::string* error) {
    std::memset(report, 0, sizeof(*report));
    report->struct_size = sizeof(*report);
    report->struct_version = EF_MODEL_RECONCILE_REPORT_VERSION;
    for (auto& entry : data.records) {
        Record& record = entry.second;
        if (record.state == EF_MODEL_STATE_DOWNLOADING ||
            record.state == EF_MODEL_STATE_VALIDATING ||
            record.state == EF_MODEL_STATE_INSTALLING) {
            record.state = EF_MODEL_STATE_FAILED;
            ++report->transient_recovered;
        }
        if (!record.manifest_loaded) {
            if (record.state != EF_MODEL_STATE_QUARANTINED) {
                record.state = EF_MODEL_STATE_QUARANTINED;
                ++report->integrity_quarantined;
            }
            continue;
        }
        if (record.state == EF_MODEL_STATE_INSTALLED) {
            bool intact = false;
            verify_blob_locked(record, &intact);
            if (!intact) {
                record.state = EF_MODEL_STATE_QUARANTINED;
                ++report->integrity_quarantined;
            }
        }
    }
    for (auto it = data.active.begin(); it != data.active.end();) {
        ActivePointer& pointer = it->second;
        if (pointer.version != 0) {
            const ModelKey key{it->first.first, pointer.version, it->first.second};
            const auto record_it = data.records.find(key);
            if (record_it == data.records.end() ||
                record_it->second.state != EF_MODEL_STATE_INSTALLED) {
                pointer.version = 0;
                ++report->active_pointers_cleared;
            }
        }
        ++it;
    }
    for (const auto& entry : data.records) {
        if (entry.second.state == EF_MODEL_STATE_QUARANTINED) ++report->quarantined_total;
    }

    std::error_code ec;
    const fs::path staging = fs::path(root_) / "staging";
    if (fs::exists(staging, ec)) {
        for (fs::directory_iterator it(staging, ec), end; !ec && it != end; it.increment(ec)) {
            if (it->is_regular_file(ec)) {
                std::error_code remove_ec;
                if (fs::remove(it->path(), remove_ec) && !remove_ec) {
                    ++report->orphan_staging_removed;
                }
            }
        }
    }
    const std::set<std::string> referenced = referenced_blobs(data, false);
    const fs::path blobs = fs::path(root_) / "blobs";
    ec.clear();
    if (fs::exists(blobs, ec)) {
        for (fs::directory_iterator it(blobs, ec), end; !ec && it != end; it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            if (referenced.find(it->path().filename().string()) == referenced.end()) {
                ++report->orphan_blobs_found;
            }
        }
    }
    (void)error;
    return EF_OK;
}

ef_status_t ModelRegistry::install_locked(
    const ModelKey& key,
    const ManifestData& manifest,
    const ef_capability_snapshot_t* snapshot,
    const std::string& source_path,
    bool from_transfer,
    Record* out_record,
    std::string* error) {
    if (snapshot != nullptr) {
        ef_status_t status = validate_snapshot(snapshot, error);
        if (status != EF_OK) return status;
        const Record probe_record{manifest, true, data_.records.at(key).state, 0, ""};
        ef_model_compatibility_result_t result;
        evaluate_compatibility(key, probe_record, *snapshot, &result);
        if (result.verdict != EF_MODEL_VERDICT_COMPATIBLE) {
            status = set_state_locked(key, EF_MODEL_STATE_FAILED, error);
            if (status != EF_OK) return status;
            return fail(error, EF_NOT_SUPPORTED,
                        std::string("model is not compatible with the capability snapshot: ") +
                            result.detail);
        }
    }
    if (manifest.artifacts.size() != 1) {
        const ef_status_t status = set_state_locked(key, EF_MODEL_STATE_FAILED, error);
        if (status != EF_OK) return status;
        return fail(error, EF_NOT_SUPPORTED, "multi-artifact install is not supported in this slice");
    }
    const ArtifactData& artifact = manifest.artifacts[0];

    std::error_code ec;
    if (!fs::exists(source_path, ec) || !fs::is_regular_file(source_path, ec)) {
        const ef_status_t status = set_state_locked(key, EF_MODEL_STATE_FAILED, error);
        if (status != EF_OK) return status;
        return fail(error, EF_NOT_FOUND, "candidate artifact file was not found");
    }
    const std::uint64_t source_size = fs::file_size(source_path, ec);
    if (ec || source_size != artifact.size_bytes) {
        const ef_status_t status = set_state_locked(key, EF_MODEL_STATE_FAILED, error);
        if (status != EF_OK) return status;
        return fail(error, EF_INTEGRITY, "candidate artifact size does not match manifest");
    }
    std::string source_sha;
    if (!sha256_file(source_path, &source_sha, nullptr) || source_sha != artifact.sha256) {
        const ef_status_t status = set_state_locked(key, EF_MODEL_STATE_FAILED, error);
        if (status != EF_OK) return status;
        return fail(error, EF_INTEGRITY, "candidate artifact digest does not match manifest");
    }

    if (!data_.records.count(key)) return fail(error, EF_NOT_FOUND, "model record not found");
    (void)from_transfer;
    if (!from_transfer) {
        ef_status_t status = set_state_locked(key, EF_MODEL_STATE_VALIDATING, error);
        if (status != EF_OK) return status;
    }
    {
        ef_status_t status = set_state_locked(key, EF_MODEL_STATE_INSTALLING, error);
        if (status != EF_OK) return status;
    }

    const RegistryData snapshot_data = data_;
    const std::set<std::string> installed_blobs = referenced_blobs(snapshot_data, true);
    std::uint64_t projected = 0;
    {
        std::map<std::string, std::uint64_t> sizes;
        for (const auto& entry : snapshot_data.records) {
            if (entry.second.state != EF_MODEL_STATE_INSTALLED || !entry.second.manifest_loaded) continue;
            for (const ArtifactData& existing : entry.second.manifest.artifacts) {
                sizes[existing.sha256] = existing.size_bytes;
            }
        }
        sizes[artifact.sha256] = artifact.size_bytes;
        for (const auto& entry : sizes) projected += entry.second;
    }
    if (snapshot_data.quota_bytes > 0 && projected > snapshot_data.quota_bytes) {
        const ef_status_t status = set_state_locked(key, EF_MODEL_STATE_FAILED, error);
        if (status != EF_OK) return status;
        return fail(error, EF_QUOTA, "model storage quota would be exceeded");
    }
    (void)installed_blobs;

    const ef_status_t meta_status = ensure_manifest_meta(manifest, error);
    if (meta_status != EF_OK) return meta_status;

    const std::string temp = (fs::path(root_) / "staging" /
                              ("install-" + nonce() + ".part")).string();
    const int in = ::open(source_path.c_str(), O_RDONLY);
    if (in < 0) {
        const ef_status_t status = set_state_locked(key, EF_MODEL_STATE_FAILED, error);
        if (status != EF_OK) return status;
        return fail(error, EF_RUNTIME_ERROR, "cannot open candidate artifact");
    }
    const int out_fd = ::open(temp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (out_fd < 0) {
        ::close(in);
        const ef_status_t status = set_state_locked(key, EF_MODEL_STATE_FAILED, error);
        if (status != EF_OK) return status;
        return fail(error, EF_RUNTIME_ERROR, "cannot create staging artifact");
    }
    Sha256 hasher;
    std::uint64_t copied = 0;
    bool copy_ok = true;
    char buffer[65536];
    while (true) {
        const ssize_t got = ::read(in, buffer, sizeof buffer);
        if (got < 0) {
            if (errno == EINTR) continue;
            copy_ok = false;
            break;
        }
        if (got == 0) break;
        hasher.update(buffer, static_cast<std::size_t>(got));
        if (!write_all(out_fd, buffer, static_cast<std::size_t>(got))) {
            copy_ok = false;
            break;
        }
        copied += static_cast<std::uint64_t>(got);
    }
    ::close(in);
    if (copy_ok && ::fsync(out_fd) != 0) copy_ok = false;
    if (::close(out_fd) != 0) copy_ok = false;
    const std::string copied_sha = hasher.hex_digest();
    if (!copy_ok || copied != artifact.size_bytes || copied_sha != artifact.sha256) {
        ::unlink(temp.c_str());
        const ef_status_t status = set_state_locked(key, EF_MODEL_STATE_FAILED, error);
        if (status != EF_OK) return status;
        return fail(error, copy_ok ? EF_INTEGRITY : EF_RUNTIME_ERROR,
                    copy_ok ? "candidate artifact changed during install"
                            : "failed to stage candidate artifact");
    }
    const std::string blob = blob_path(artifact.sha256);
    if (::rename(temp.c_str(), blob.c_str()) != 0) {
        ::unlink(temp.c_str());
        const ef_status_t status = set_state_locked(key, EF_MODEL_STATE_FAILED, error);
        if (status != EF_OK) return status;
        return fail(error, EF_RUNTIME_ERROR, "cannot commit artifact blob");
    }
    fsync_dir((fs::path(root_) / "blobs").string());

    RegistryData next = snapshot_data;
    auto record_it = next.records.find(key);
    if (record_it == next.records.end()) return fail(error, EF_NOT_FOUND, "model record not found");
    record_it->second.state = EF_MODEL_STATE_INSTALLED;
    record_it->second.lru_rank = next.next_lru++;
    record_it->second.manifest = manifest;
    record_it->second.manifest_loaded = true;
    const ef_status_t persisted = persist_locked(next, error);
    if (persisted != EF_OK) {
        return persisted;
    }
    if (data_.records.count(key) == 0) return fail(error, EF_NOT_FOUND, "model record not found");
    data_ = std::move(next);
    *out_record = data_.records.at(key);
    return EF_OK;
}

ef_status_t ModelRegistry::import_file(
    const ManifestData& manifest,
    const ef_capability_snapshot_t* snapshot,
    const std::string& source_path,
    Record* out_record,
    std::string* error) {
    if (out_record == nullptr) return fail(error, EF_INVALID_ARGUMENT, "record output is null");
    std::lock_guard<std::mutex> lock(mutex_);
    const ModelKey key{manifest.model_id, manifest.version, manifest.variant};
    const auto existing = data_.records.find(key);
    if (existing != data_.records.end()) {
        if (existing->second.manifest.digest != manifest.digest) {
            return fail(error, EF_CONFLICT,
                        "model identity already registered with a different manifest digest");
        }
        if (existing->second.state == EF_MODEL_STATE_INSTALLED) {
            if (snapshot != nullptr) {
                const ef_status_t status = validate_snapshot(snapshot, error);
                if (status != EF_OK) return status;
            }
            *out_record = existing->second;
            return EF_OK;
        }
    }
    Record ignored;
    const ef_status_t registered = register_locked(manifest, &ignored, nullptr, error);
    if (registered != EF_OK) return registered;
    return install_locked(key, manifest, snapshot, source_path, false, out_record, error);
}

ef_status_t ModelRegistry::begin_transfer(
    const ManifestData& manifest,
    std::shared_ptr<Transfer>* out_transfer,
    Record* out_record,
    std::string* error) {
    if (out_transfer == nullptr || out_record == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, "transfer output is null");
    }
    *out_transfer = nullptr;
    std::lock_guard<std::mutex> lock(mutex_);
    const ModelKey key{manifest.model_id, manifest.version, manifest.variant};
    if (active_transfers_.count(key) != 0) {
        return fail(error, EF_CONFLICT, "a transfer for this model identity is already active");
    }
    const auto existing = data_.records.find(key);
    if (existing != data_.records.end()) {
        if (existing->second.manifest.digest != manifest.digest) {
            return fail(error, EF_CONFLICT,
                        "model identity already registered with a different manifest digest");
        }
        if (existing->second.state == EF_MODEL_STATE_INSTALLED) {
            return fail(error, EF_INVALID_STATE, "model version is already installed");
        }
        if (!existing->second.manifest_loaded) {
            return fail(error, EF_INVALID_STATE, "model metadata is quarantined and cannot be updated");
        }
    } else {
        const ef_status_t meta_status = ensure_manifest_meta(manifest, error);
        if (meta_status != EF_OK) return meta_status;
        RegistryData next = data_;
        Record record;
        record.manifest = manifest;
        record.manifest_loaded = true;
        record.state = EF_MODEL_STATE_REGISTERED;
        record.lru_rank = next.next_lru++;
        next.records.emplace(key, record);
        const ef_status_t persisted = persist_locked(next, error);
        if (persisted != EF_OK) return persisted;
        data_ = std::move(next);
    }
    if (data_.records.at(key).state != EF_MODEL_STATE_DOWNLOADING) {
        RegistryData next = data_;
        next.records.at(key).state = EF_MODEL_STATE_DOWNLOADING;
        const ef_status_t persisted = persist_locked(next, error);
        if (persisted != EF_OK) return persisted;
        data_ = std::move(next);
    }
    const ManifestData& stored = data_.records.at(key).manifest;
    auto transfer = std::make_shared<Transfer>();
    transfer->registry = shared_from_this();
    transfer->id = next_transfer_id_++;
    transfer->key = key;
    transfer->manifest_digest = stored.digest;
    transfer->artifact_sha256 = stored.artifacts[0].sha256;
    transfer->expected_size = stored.artifacts[0].size_bytes;
    transfer->total_bytes = transfer->expected_size;
    active_transfers_[key] = transfer->id;
    *out_record = data_.records.at(key);
    *out_transfer = transfer;
    return EF_OK;
}

ef_status_t ModelRegistry::transfer_progress(
    Transfer& transfer,
    std::uint64_t bytes_received,
    std::uint64_t total_bytes,
    std::string* error) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (transfer.finished) return fail(error, EF_INVALID_STATE, "transfer is already finished");
    if (total_bytes != transfer.expected_size) {
        return fail(error, EF_INVALID_ARGUMENT, "transfer total does not match declared artifact size");
    }
    if (bytes_received > total_bytes) {
        return fail(error, EF_INVALID_ARGUMENT, "transfer progress exceeds total size");
    }
    transfer.bytes_received = bytes_received;
    transfer.total_bytes = total_bytes;
    return EF_OK;
}

ef_status_t ModelRegistry::transfer_complete(
    Transfer& transfer,
    const std::string& staged_path,
    Record* out_record,
    std::string* error) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (transfer.finished) {
        return fail(error, EF_INVALID_STATE, "duplicate or late transfer completion callback");
    }
    const auto it = data_.records.find(transfer.key);
    if (it == data_.records.end() || !it->second.manifest_loaded) {
        transfer.finished = true;
        active_transfers_.erase(transfer.key);
        return fail(error, EF_INVALID_STATE, "model metadata is unavailable for transfer completion");
    }
    const ManifestData manifest = it->second.manifest;
    ef_status_t status = install_locked(transfer.key, manifest, nullptr, staged_path, true,
                                        out_record, error);
    transfer.finished = true;
    active_transfers_.erase(transfer.key);
    if (status != EF_OK) return status;
    return EF_OK;
}

ef_status_t ModelRegistry::transfer_cancel(Transfer& transfer, std::string* error) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (transfer.finished) return fail(error, EF_INVALID_STATE, "transfer is already finished");
    const auto it = data_.records.find(transfer.key);
    if (it != data_.records.end() && it->second.state == EF_MODEL_STATE_DOWNLOADING) {
        RegistryData next = data_;
        next.records.at(transfer.key).state = EF_MODEL_STATE_REGISTERED;
        const ef_status_t persisted = persist_locked(next, error);
        if (persisted != EF_OK) return persisted;
        data_ = std::move(next);
    }
    transfer.finished = true;
    active_transfers_.erase(transfer.key);
    return EF_OK;
}

ef_status_t ModelRegistry::transfer_fail(Transfer& transfer, std::string* error) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (transfer.finished) return fail(error, EF_INVALID_STATE, "transfer is already finished");
    const auto it = data_.records.find(transfer.key);
    if (it != data_.records.end()) {
        RegistryData next = data_;
        next.records.at(transfer.key).state = EF_MODEL_STATE_FAILED;
        const ef_status_t persisted = persist_locked(next, error);
        if (persisted != EF_OK) return persisted;
        data_ = std::move(next);
    }
    transfer.finished = true;
    active_transfers_.erase(transfer.key);
    return EF_OK;
}

void ModelRegistry::abandon_transfer(const Transfer& transfer) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = active_transfers_.find(transfer.key);
    if (it != active_transfers_.end() && it->second == transfer.id) {
        active_transfers_.erase(it);
    }
}

ef_status_t ModelRegistry::activate(
    const std::string& model_id,
    std::int64_t version,
    const std::string& variant,
    std::uint64_t expected_generation,
    std::uint64_t* out_generation,
    std::string* error) {
    if (out_generation == nullptr) return fail(error, EF_INVALID_ARGUMENT, "generation output is null");
    std::lock_guard<std::mutex> lock(mutex_);
    const ModelKey key{model_id, version, variant};
    const auto it = data_.records.find(key);
    if (it == data_.records.end()) return fail(error, EF_NOT_FOUND, "model record not found");
    if (it->second.state != EF_MODEL_STATE_INSTALLED) {
        return fail(error, EF_INVALID_STATE, "only installed model versions can be activated");
    }
    bool intact = false;
    verify_blob_locked(it->second, &intact);
    const auto pointer_key = std::make_pair(model_id, variant);
    const ActivePointer current = data_.active.count(pointer_key) != 0
                                      ? data_.active.at(pointer_key)
                                      : ActivePointer{};
    if (!intact) {
        RegistryData next = data_;
        next.records.at(key).state = EF_MODEL_STATE_QUARANTINED;
        if (next.active.count(pointer_key) != 0 && next.active.at(pointer_key).version == version) {
            next.active.at(pointer_key).version = 0;
        }
        const ef_status_t persisted = persist_locked(next, error);
        if (persisted != EF_OK) return persisted;
        data_ = std::move(next);
        return fail(error, EF_INTEGRITY, "installed artifact failed integrity verification");
    }
    if (expected_generation != 0 && expected_generation != current.generation) {
        return fail(error, EF_STALE, "activation generation is stale");
    }
    if (current.version == version && current.generation > 0) {
        *out_generation = current.generation;
        return EF_OK;
    }
    RegistryData next = data_;
    ActivePointer updated;
    updated.version = version;
    updated.generation = current.generation + 1;
    next.active[pointer_key] = updated;
    next.records.at(key).lru_rank = next.next_lru++;
    const ef_status_t persisted = persist_locked(next, error);
    if (persisted != EF_OK) return persisted;
    data_ = std::move(next);
    *out_generation = updated.generation;
    return EF_OK;
}

ef_status_t ModelRegistry::rollback(
    const std::string& model_id,
    std::int64_t target_version,
    const std::string& variant,
    std::uint64_t expected_generation,
    std::uint64_t* out_generation,
    std::string* error) {
    return activate(model_id, target_version, variant, expected_generation, out_generation, error);
}

ef_status_t ModelRegistry::acquire_lease(
    const std::string& model_id,
    std::int64_t version,
    const std::string& variant,
    std::shared_ptr<Lease>* out_lease,
    Record* out_record,
    std::string* error) {
    if (out_lease == nullptr || out_record == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, "lease output is null");
    }
    *out_lease = nullptr;
    std::lock_guard<std::mutex> lock(mutex_);
    std::int64_t resolved_version = version;
    if (resolved_version == 0) {
        const auto pointer_it = data_.active.find(std::make_pair(model_id, variant));
        if (pointer_it == data_.active.end() || pointer_it->second.version == 0) {
            return fail(error, EF_NOT_FOUND, "no active version exists for this model variant");
        }
        resolved_version = pointer_it->second.version;
    }
    const ModelKey key{model_id, resolved_version, variant};
    const auto it = data_.records.find(key);
    if (it == data_.records.end()) return fail(error, EF_NOT_FOUND, "model record not found");
    if (it->second.state != EF_MODEL_STATE_INSTALLED) {
        return fail(error, EF_INVALID_STATE, "only installed model versions can be leased");
    }
    RegistryData next = data_;
    next.records.at(key).lru_rank = next.next_lru++;
    const ef_status_t persisted = persist_locked(next, error);
    if (persisted != EF_OK) return persisted;
    data_ = std::move(next);
    ++pins_[key];
    auto lease = std::make_shared<Lease>();
    lease->registry = shared_from_this();
    lease->key = key;
    *out_record = data_.records.at(key);
    *out_lease = lease;
    return EF_OK;
}

void ModelRegistry::release_lease(const ModelKey& key) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = pins_.find(key);
    if (it == pins_.end()) return;
    if (it->second > 0) --it->second;
    if (it->second == 0) pins_.erase(it);
}

ef_status_t ModelRegistry::remove(
    const std::string& model_id,
    std::int64_t version,
    const std::string& variant,
    std::uint32_t flags,
    std::string* error) {
    if ((flags & ~EF_MODEL_REMOVE_ALLOW_DEACTIVATE) != 0) {
        return fail(error, EF_INVALID_ARGUMENT, "unknown remove flag set");
    }
    std::lock_guard<std::mutex> lock(mutex_);
    const ModelKey key{model_id, version, variant};
    const auto it = data_.records.find(key);
    if (it == data_.records.end()) return fail(error, EF_NOT_FOUND, "model record not found");
    if (record_pinned_locked(key)) {
        return fail(error, EF_PINNED, "model version is pinned by an active lease");
    }
    if (it->second.state == EF_MODEL_STATE_DOWNLOADING ||
        it->second.state == EF_MODEL_STATE_VALIDATING ||
        it->second.state == EF_MODEL_STATE_INSTALLING) {
        return fail(error, EF_INVALID_STATE, "model version has an operation in progress");
    }
    const auto pointer_key = std::make_pair(model_id, variant);
    const bool active = data_.active.count(pointer_key) != 0 &&
                        data_.active.at(pointer_key).version == version;
    if (active && (flags & EF_MODEL_REMOVE_ALLOW_DEACTIVATE) == 0) {
        return fail(error, EF_INVALID_STATE, "active model version requires deactivation flag or replacement");
    }
    const ManifestData removed_manifest = it->second.manifest;
    const bool removed_loaded = it->second.manifest_loaded;
    RegistryData next = data_;
    next.records.erase(key);
    if (active) {
        next.active.at(pointer_key).version = 0;
    }
    const ef_status_t persisted = persist_locked(next, error);
    if (persisted != EF_OK) return persisted;
    data_ = std::move(next);

    if (removed_loaded) {
        const std::set<std::string> remaining = referenced_blobs(data_, false);
        for (const ArtifactData& artifact : removed_manifest.artifacts) {
            if (remaining.find(artifact.sha256) != remaining.end()) continue;
            const std::string blob = blob_path(artifact.sha256);
            std::error_code ec;
            if (fs::exists(blob, ec)) {
                if (!fs::remove(blob, ec) || ec) {
                    return fail(error, EF_RUNTIME_ERROR,
                                "metadata committed but blob delete failed; orphan left for reconcile");
                }
            }
        }
    }
    return EF_OK;
}

ef_status_t ModelRegistry::cache_stats(ef_model_cache_stats_t* out, std::string* error) const {
    if (out == nullptr) return fail(error, EF_INVALID_ARGUMENT, "stats output is null");
    std::lock_guard<std::mutex> lock(mutex_);
    ef_model_cache_stats_t stats;
    std::memset(&stats, 0, sizeof stats);
    stats.struct_size = sizeof stats;
    stats.struct_version = EF_MODEL_CACHE_STATS_VERSION;
    stats.quota_bytes = data_.quota_bytes;
    stats.unique_bytes = unique_installed_bytes(data_);
    for (const auto& entry : data_.records) {
        const ModelKey& key = entry.first;
        const Record& record = entry.second;
        ++stats.total_records;
        if (record.state != EF_MODEL_STATE_INSTALLED) continue;
        ++stats.installed_records;
        const auto pointer_it = data_.active.find(std::make_pair(key.model_id, key.variant));
        const bool active = pointer_it != data_.active.end() &&
                            pointer_it->second.version == key.version &&
                            pointer_it->second.version != 0;
        const bool pinned = record_pinned_locked(key);
        if (active || pinned) {
            ++stats.pinned_records;
        } else {
            ++stats.evictable_records;
        }
    }
    // evictable bytes: installed blobs referenced only by evictable records
    std::map<std::string, std::uint64_t> blob_sizes;
    std::map<std::string, bool> blob_evictable;
    for (const auto& entry : data_.records) {
        const ModelKey& key = entry.first;
        const Record& record = entry.second;
        if (record.state != EF_MODEL_STATE_INSTALLED || !record.manifest_loaded) continue;
        const auto pointer_it = data_.active.find(std::make_pair(key.model_id, key.variant));
        const bool active = pointer_it != data_.active.end() &&
                            pointer_it->second.version == key.version &&
                            pointer_it->second.version != 0;
        const bool evictable = !active && !record_pinned_locked(key);
        for (const ArtifactData& artifact : record.manifest.artifacts) {
            blob_sizes[artifact.sha256] = artifact.size_bytes;
            if (blob_evictable.find(artifact.sha256) == blob_evictable.end()) {
                blob_evictable[artifact.sha256] = evictable;
            } else {
                blob_evictable[artifact.sha256] = blob_evictable[artifact.sha256] && evictable;
            }
        }
    }
    for (const auto& entry : blob_evictable) {
        if (entry.second) stats.evictable_bytes += blob_sizes.at(entry.first);
    }
    const std::set<std::string> referenced = referenced_blobs(data_, false);
    std::error_code ec;
    const fs::path blobs = fs::path(root_) / "blobs";
    if (fs::exists(blobs, ec)) {
        for (fs::directory_iterator it(blobs, ec), end; !ec && it != end; it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            const std::string name = it->path().filename().string();
            if (referenced.find(name) == referenced.end()) {
                ++stats.orphan_blobs;
                const std::uint64_t size = fs::file_size(it->path(), ec);
                if (!ec) stats.orphan_blob_bytes += size;
            }
        }
    }
    *out = stats;
    return EF_OK;
}

ef_status_t ModelRegistry::cache_set_quota(std::uint64_t quota_bytes, std::string* error) {
    std::lock_guard<std::mutex> lock(mutex_);
    RegistryData next = data_;
    next.quota_bytes = quota_bytes;
    const ef_status_t persisted = persist_locked(next, error);
    if (persisted != EF_OK) return persisted;
    data_ = std::move(next);
    return EF_OK;
}

ef_status_t ModelRegistry::cache_evict(
    std::uint64_t target_max_bytes,
    std::uint64_t* out_freed_bytes,
    std::string* error) {
    if (out_freed_bytes == nullptr) return fail(error, EF_INVALID_ARGUMENT, "freed output is null");
    *out_freed_bytes = 0;
    std::lock_guard<std::mutex> lock(mutex_);
    const std::uint64_t before_unique = unique_installed_bytes(data_);
    if (before_unique <= target_max_bytes) return EF_OK;

    struct Candidate {
        ModelKey key;
        std::uint64_t lru;
        std::uint64_t bytes;
    };
    std::vector<Candidate> candidates;
    for (const auto& entry : data_.records) {
        const ModelKey& key = entry.first;
        const Record& record = entry.second;
        if (record.state != EF_MODEL_STATE_INSTALLED) continue;
        const auto pointer_it = data_.active.find(std::make_pair(key.model_id, key.variant));
        const bool active = pointer_it != data_.active.end() &&
                            pointer_it->second.version == key.version &&
                            pointer_it->second.version != 0;
        if (active || record_pinned_locked(key)) continue;
        std::uint64_t bytes = 0;
        for (const ArtifactData& artifact : record.manifest.artifacts) bytes += artifact.size_bytes;
        candidates.push_back(Candidate{key, record.lru_rank, bytes});
    }
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
        if (a.lru != b.lru) return a.lru < b.lru;
        if (a.bytes != b.bytes) return a.bytes > b.bytes;
        return a.key < b.key;
    });

    RegistryData trial = data_;
    bool reachable = false;
    for (const Candidate& candidate : candidates) {
        trial.records.erase(candidate.key);
        if (unique_installed_bytes(trial) <= target_max_bytes) {
            reachable = true;
            break;
        }
    }
    if (!reachable) {
        return fail(error, EF_QUOTA,
                    "requested cache target cannot be reached without evicting pinned or active models");
    }
    const std::set<std::string> before_blobs = referenced_blobs(data_, true);
    const std::set<std::string> after_blobs = referenced_blobs(trial, true);
    const std::set<std::string> all_remaining = referenced_blobs(trial, false);
    const std::uint64_t after_unique = unique_installed_bytes(trial);
    const ef_status_t persisted = persist_locked(trial, error);
    if (persisted != EF_OK) return persisted;
    data_ = std::move(trial);
    for (const std::string& sha : before_blobs) {
        if (after_blobs.find(sha) != after_blobs.end()) continue;
        if (all_remaining.find(sha) != all_remaining.end()) continue;
        const std::string blob = blob_path(sha);
        std::error_code ec;
        if (fs::exists(blob, ec)) {
            if (!fs::remove(blob, ec) || ec) {
                *out_freed_bytes = before_unique > after_unique ? before_unique - after_unique : 0;
                return fail(error, EF_RUNTIME_ERROR,
                            "metadata committed but blob delete failed; orphan left for reconcile");
            }
        }
    }
    *out_freed_bytes = before_unique > after_unique ? before_unique - after_unique : 0;
    return EF_OK;
}

ef_status_t ModelRegistry::reconcile(
    ef_model_reconcile_report_t* out_report,
    std::string* error) {
    if (out_report == nullptr) return fail(error, EF_INVALID_ARGUMENT, "report output is null");
    std::lock_guard<std::mutex> lock(mutex_);
    RegistryData next = data_;
    ef_model_reconcile_report_t report;
    const ef_status_t status = reconcile_locked(next, &report, error);
    if (status != EF_OK) return status;
    report.corrupt_metadata = corrupt_metadata_flag_ ? 1u : 0u;
    const ef_status_t persisted = persist_locked(next, error);
    if (persisted != EF_OK) return persisted;
    data_ = std::move(next);
    *out_report = report;
    return EF_OK;
}

ef_status_t ModelRegistry::check_compatible(
    const std::string& model_id,
    std::int64_t version,
    const std::string& variant,
    const ef_capability_snapshot_t* snapshot,
    ef_model_compatibility_result_t* out_result,
    std::string* error) {
    if (out_result == nullptr) return fail(error, EF_INVALID_ARGUMENT, "result output is null");
    const ef_status_t valid = validate_snapshot(snapshot, error);
    if (valid != EF_OK) return valid;
    std::lock_guard<std::mutex> lock(mutex_);
    const ModelKey key{model_id, version, variant};
    const auto it = data_.records.find(key);
    if (it == data_.records.end()) return fail(error, EF_NOT_FOUND, "model record not found");
    evaluate_compatibility(key, it->second, *snapshot, out_result);
    return EF_OK;
}

ef_status_t ModelRegistry::discover_compatible(
    const ef_capability_snapshot_t* snapshot,
    std::size_t capacity,
    std::vector<ef_model_compatibility_result_t>* out_results,
    std::size_t* out_total,
    std::string* error) {
    const ef_status_t valid = validate_snapshot(snapshot, error);
    if (valid != EF_OK) return valid;
    std::lock_guard<std::mutex> lock(mutex_);
    if (out_total != nullptr) *out_total = data_.records.size();
    if (out_results != nullptr) {
        out_results->clear();
        std::size_t index = 0;
        for (const auto& entry : data_.records) {
            if (index++ < capacity) {
                ef_model_compatibility_result_t result;
                evaluate_compatibility(entry.first, entry.second, *snapshot, &result);
                out_results->push_back(result);
            }
        }
    }
    return EF_OK;
}

}  // namespace edgeflow::model
