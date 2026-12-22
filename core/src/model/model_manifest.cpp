#include "model/model_manifest.h"

#include "model/sha256.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <limits>
#include <set>
#include <sstream>

namespace edgeflow::model {

namespace {

constexpr std::uint64_t kMaxArtifactBytes = 1ull << 40; // 1 TiB bound
constexpr std::uint64_t kMaxTensorBytes = 1ull << 40;

bool starts_with(const std::string& value, const std::string& prefix) {
    return value.size() >= prefix.size() &&
           value.compare(0, prefix.size(), prefix) == 0;
}

bool charset(const std::string& value, const char* allowed) {
    if (value.empty()) return false;
    for (char c : value) {
        if (std::strchr(allowed, c) == nullptr) return false;
    }
    return true;
}

bool is_ident(const std::string& value, std::size_t max_len) {
    return value.size() >= 1 && value.size() <= max_len &&
           charset(value, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-");
}

bool is_token(const std::string& value, std::size_t max_len) {
    return value.size() <= max_len &&
           (value.empty() ||
            charset(value, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._+-"));
}

bool is_ref(const std::string& value, std::size_t max_len) {
    return value.size() <= max_len &&
           (value.empty() ||
            charset(value, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._:/@+-"));
}

bool is_op_name(const std::string& value) {
    return value.size() >= 1 && value.size() <= 64 &&
           charset(value, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_:./-");
}

bool is_ident_path_allowed(const std::string& value) {
    if (value.empty()) return false;
    for (char c : value) {
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                        (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-' ||
                        c == '/';
        if (!ok) return false;
    }
    return true;
}

bool is_artifact_path(const std::string& value) {
    if (!is_ident_path_allowed(value)) return false;
    if (value.size() > EF_MODEL_ARTIFACT_PATH_MAX) return false;
    if (value.front() == '/' || value.back() == '/') return false;
    if (value.find("//") != std::string::npos) return false;
    if (value.find("..") != std::string::npos) return false;
    return true;
}

ef_status_t fail(std::string* error, ef_status_t status, const char* message) {
    if (error != nullptr) *error = message;
    return status;
}

bool dtype_valid(std::int32_t dtype) {
    return dtype >= EF_DTYPE_FLOAT32 && dtype <= EF_DTYPE_BOOL;
}

ef_status_t validate_tensor(const TensorContractData& tensor, const char* label, std::string* error) {
    if (!dtype_valid(tensor.dtype)) {
        std::string message = std::string(label) + " contract has invalid dtype";
        return fail(error, EF_INVALID_ARGUMENT, message.c_str());
    }
    if (tensor.rank == 0 || tensor.rank > EF_MAX_TENSOR_RANK) {
        std::string message = std::string(label) + " contract rank is out of range";
        return fail(error, EF_INVALID_ARGUMENT, message.c_str());
    }
    std::uint64_t elements = 1;
    for (std::uint32_t i = 0; i < tensor.rank; ++i) {
        if (tensor.dimensions[i] == 0) {
            std::string message = std::string(label) + " contract has a zero dimension";
            return fail(error, EF_INVALID_ARGUMENT, message.c_str());
        }
        if (elements > kMaxTensorBytes / tensor.dimensions[i]) {
            std::string message = std::string(label) + " contract dimensions overflow";
            return fail(error, EF_INVALID_ARGUMENT, message.c_str());
        }
        elements *= tensor.dimensions[i];
    }
    if (elements > kMaxTensorBytes) {
        std::string message = std::string(label) + " contract element count is too large";
        return fail(error, EF_INVALID_ARGUMENT, message.c_str());
    }
    return EF_OK;
}

ef_status_t validate_manifest_fields(ManifestData* data, std::string* error) {
    if (!is_ident(data->model_id, EF_MODEL_ID_MAX)) {
        return fail(error, EF_INVALID_ARGUMENT, "model_id is missing or invalid");
    }
    if (data->version < 1) {
        return fail(error, EF_INVALID_ARGUMENT, "version must be a positive integer");
    }
    if (!is_ident(data->variant, EF_MODEL_VARIANT_MAX)) {
        return fail(error, EF_INVALID_ARGUMENT, "variant is missing or invalid");
    }
    if (!is_token(data->precision, 16) || data->precision.empty()) {
        return fail(error, EF_INVALID_ARGUMENT, "precision is missing or invalid");
    }
    if (!is_token(data->backend, 16)) {
        return fail(error, EF_INVALID_ARGUMENT, "backend is invalid");
    }
    if (!is_token(data->quality, 16)) {
        return fail(error, EF_INVALID_ARGUMENT, "quality is invalid");
    }
    if (!is_ref(data->license, EF_MODEL_REF_MAX) || data->license.empty()) {
        return fail(error, EF_INVALID_ARGUMENT, "license is missing or invalid");
    }
    if (!is_ref(data->sbom_ref, EF_MODEL_REF_MAX)) {
        return fail(error, EF_INVALID_ARGUMENT, "sbom_ref is invalid");
    }
    if (!is_ident(data->format, EF_MODEL_FORMAT_MAX) || data->format.empty()) {
        return fail(error, EF_INVALID_ARGUMENT, "artifact format is missing or invalid");
    }
    if (data->min_abi_version < 1) {
        return fail(error, EF_INVALID_ARGUMENT, "min_abi_version must be >= 1");
    }
    if (!is_token(data->runtime_id, EF_MODEL_TOKEN_MAX)) {
        return fail(error, EF_INVALID_ARGUMENT, "runtime_id is invalid");
    }
    if (!is_token(data->required_precision, 16) || data->required_precision.empty()) {
        return fail(error, EF_INVALID_ARGUMENT, "required_precision is missing or invalid");
    }
    if (!is_token(data->required_backend, 16)) {
        return fail(error, EF_INVALID_ARGUMENT, "required_backend is invalid");
    }
    if ((data->required_capabilities & ~static_cast<std::uint64_t>(EF_MODEL_CAP_KNOWN_MASK)) != 0) {
        return fail(error, EF_INVALID_ARGUMENT, "required_capabilities contains unknown bits");
    }
    if (data->required_ops.size() > EF_MODEL_MAX_REQUIRED_OPS) {
        return fail(error, EF_INVALID_ARGUMENT, "too many required ops");
    }
    std::sort(data->required_ops.begin(), data->required_ops.end());
    data->required_ops.erase(
        std::unique(data->required_ops.begin(), data->required_ops.end()),
        data->required_ops.end());
    for (const std::string& op : data->required_ops) {
        if (!is_op_name(op)) {
            return fail(error, EF_INVALID_ARGUMENT, "required op name is invalid");
        }
    }
    if (data->artifacts.empty() || data->artifacts.size() > EF_MODEL_MAX_ARTIFACTS) {
        return fail(error, EF_INVALID_ARGUMENT, "artifact inventory is empty or too large");
    }
    std::set<std::string> paths;
    for (ArtifactData& artifact : data->artifacts) {
        if (!is_artifact_path(artifact.path)) {
            return fail(error, EF_INVALID_ARGUMENT, "artifact path is missing or invalid");
        }
        if (!paths.insert(artifact.path).second) {
            return fail(error, EF_INVALID_ARGUMENT, "duplicate artifact path");
        }
        if (artifact.size_bytes == 0 || artifact.size_bytes > kMaxArtifactBytes) {
            return fail(error, EF_INVALID_ARGUMENT, "artifact size is out of bounds");
        }
        if (!is_sha256_hex(artifact.sha256)) {
            return fail(error, EF_INVALID_ARGUMENT, "artifact sha256 is malformed");
        }
    }
    std::sort(data->artifacts.begin(), data->artifacts.end(),
              [](const ArtifactData& left, const ArtifactData& right) {
                  return left.path < right.path;
              });
    ef_status_t status = validate_tensor(data->input, "input", error);
    if (status != EF_OK) return status;
    status = validate_tensor(data->output, "output", error);
    if (status != EF_OK) return status;
    return EF_OK;
}

std::string contract_line(const TensorContractData& tensor) {
    std::ostringstream out;
    out << static_cast<int>(tensor.dtype) << ':' << tensor.rank << ':';
    for (std::uint32_t i = 0; i < tensor.rank; ++i) {
        if (i != 0) out << ',';
        out << tensor.dimensions[i];
    }
    return out.str();
}

bool parse_u64(const std::string& text, std::uint64_t* out) {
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

bool parse_i64(const std::string& text, std::int64_t* out) {
    if (text.empty()) return false;
    std::string digits = text;
    if (digits[0] == '-') digits = digits.substr(1);
    std::uint64_t value = 0;
    if (!parse_u64(digits, &value) || value > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
        return false;
    }
    *out = text[0] == '-' ? -static_cast<std::int64_t>(value) : static_cast<std::int64_t>(value);
    return true;
}

bool parse_version(const std::string& text, std::uint32_t* major, std::uint32_t* minor,
                   std::uint32_t* patch) {
    std::size_t first = text.find('.');
    if (first == std::string::npos) return false;
    std::size_t second = text.find('.', first + 1);
    if (second == std::string::npos) return false;
    if (text.find('.', second + 1) != std::string::npos) return false;
    std::uint64_t a = 0, b = 0, c = 0;
    if (!parse_u64(text.substr(0, first), &a) || !parse_u64(text.substr(first + 1, second - first - 1), &b) ||
        !parse_u64(text.substr(second + 1), &c)) {
        return false;
    }
    if (a > std::numeric_limits<std::uint32_t>::max() ||
        b > std::numeric_limits<std::uint32_t>::max() ||
        c > std::numeric_limits<std::uint32_t>::max()) {
        return false;
    }
    *major = static_cast<std::uint32_t>(a);
    *minor = static_cast<std::uint32_t>(b);
    *patch = static_cast<std::uint32_t>(c);
    return true;
}

bool parse_contract(const std::string& text, TensorContractData* out) {
    std::size_t c1 = text.find(':');
    if (c1 == std::string::npos) return false;
    std::size_t c2 = text.find(':', c1 + 1);
    if (c2 == std::string::npos) return false;
    std::uint64_t dtype = 0, rank = 0;
    if (!parse_u64(text.substr(0, c1), &dtype) || !parse_u64(text.substr(c1 + 1, c2 - c1 - 1), &rank)) {
        return false;
    }
    if (rank == 0 || rank > EF_MAX_TENSOR_RANK || dtype > std::numeric_limits<std::int32_t>::max()) {
        return false;
    }
    out->dtype = static_cast<std::int32_t>(dtype);
    out->rank = static_cast<std::uint32_t>(rank);
    for (std::uint32_t i = 0; i < EF_MAX_TENSOR_RANK; ++i) out->dimensions[i] = 0;
    std::string dims = text.substr(c2 + 1);
    std::size_t start = 0;
    std::uint32_t index = 0;
    while (true) {
        std::size_t comma = dims.find(',', start);
        std::string token = comma == std::string::npos ? dims.substr(start) : dims.substr(start, comma - start);
        if (index >= out->rank) return false;
        std::uint64_t value = 0;
        if (!parse_u64(token, &value) || value == 0 || value > std::numeric_limits<std::uint32_t>::max()) {
            return false;
        }
        out->dimensions[index++] = static_cast<std::uint32_t>(value);
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    return index == out->rank;
}

}  // namespace

ef_status_t manifest_from_public(
    const ef_model_manifest_t* manifest,
    ManifestData* out,
    std::string* error) {
    if (manifest == nullptr || out == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, "manifest pointer is null");
    }
    if (manifest->struct_size < sizeof(ef_model_manifest_t)) {
        return fail(error, EF_INVALID_ARGUMENT, "manifest struct_size is too small");
    }
    if (manifest->struct_version != EF_MODEL_MANIFEST_VERSION) {
        return fail(error, EF_NOT_SUPPORTED, "unsupported manifest struct_version");
    }
    if (manifest->schema_version != EF_MODEL_MANIFEST_SCHEMA_VERSION) {
        return fail(error, EF_NOT_SUPPORTED, "unsupported manifest schema_version");
    }
    if (manifest->input.struct_size < sizeof(ef_model_tensor_contract_t) ||
        manifest->output.struct_size < sizeof(ef_model_tensor_contract_t) ||
        manifest->constraints.struct_size < sizeof(ef_model_constraints_t)) {
        return fail(error, EF_INVALID_ARGUMENT, "nested manifest struct is too small");
    }
    if (manifest->input.struct_version != EF_MODEL_TENSOR_CONTRACT_VERSION ||
        manifest->output.struct_version != EF_MODEL_TENSOR_CONTRACT_VERSION ||
        manifest->constraints.struct_version != EF_MODEL_CONSTRAINTS_VERSION) {
        return fail(error, EF_NOT_SUPPORTED, "unsupported nested manifest struct_version");
    }
    if (manifest->input.flags != 0 || manifest->output.flags != 0 ||
        manifest->constraints.flags != 0) {
        return fail(error, EF_INVALID_ARGUMENT, "unknown critical manifest flag set");
    }
    if (manifest->model_id == nullptr || manifest->variant == nullptr ||
        manifest->precision == nullptr || manifest->backend == nullptr ||
        manifest->quality == nullptr || manifest->license == nullptr ||
        manifest->sbom_ref == nullptr || manifest->constraints.format == nullptr ||
        manifest->constraints.runtime_id == nullptr ||
        manifest->constraints.required_precision == nullptr ||
        manifest->constraints.required_backend == nullptr ||
        manifest->artifacts == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, "manifest has a null required field");
    }

    ManifestData data;
    data.model_id = manifest->model_id;
    data.version = manifest->version;
    data.variant = manifest->variant;
    data.precision = manifest->precision;
    data.backend = manifest->backend;
    data.quality = manifest->quality;
    data.license = manifest->license;
    data.sbom_ref = manifest->sbom_ref;
    data.format = manifest->constraints.format;
    data.min_abi_version = manifest->constraints.min_abi_version;
    data.min_runtime_major = manifest->constraints.min_runtime_major;
    data.min_runtime_minor = manifest->constraints.min_runtime_minor;
    data.min_runtime_patch = manifest->constraints.min_runtime_patch;
    data.runtime_id = manifest->constraints.runtime_id;
    data.required_precision = manifest->constraints.required_precision;
    data.required_backend = manifest->constraints.required_backend;
    data.required_capabilities = manifest->constraints.required_capabilities;
    if (manifest->constraints.required_op_count > EF_MODEL_MAX_REQUIRED_OPS) {
        return fail(error, EF_INVALID_ARGUMENT, "required_op_count is out of range");
    }
    for (std::uint32_t i = 0; i < manifest->constraints.required_op_count; ++i) {
        if (manifest->constraints.required_ops[i] == nullptr) {
            return fail(error, EF_INVALID_ARGUMENT, "required op pointer is null");
        }
        data.required_ops.emplace_back(manifest->constraints.required_ops[i]);
    }
    if (manifest->artifact_count == 0 || manifest->artifact_count > EF_MODEL_MAX_ARTIFACTS) {
        return fail(error, EF_INVALID_ARGUMENT, "artifact_count is empty or too large");
    }
    for (std::uint32_t i = 0; i < manifest->artifact_count; ++i) {
        const ef_model_artifact_t& source = manifest->artifacts[i];
        if (source.struct_size < sizeof(ef_model_artifact_t)) {
            return fail(error, EF_INVALID_ARGUMENT, "artifact struct is too small");
        }
        if (source.struct_version != EF_MODEL_ARTIFACT_VERSION) {
            return fail(error, EF_NOT_SUPPORTED, "unsupported artifact struct_version");
        }
        if (source.flags != 0) {
            return fail(error, EF_INVALID_ARGUMENT, "unknown critical artifact flag set");
        }
        if (source.path == nullptr) {
            return fail(error, EF_INVALID_ARGUMENT, "artifact path is null");
        }
        ArtifactData artifact;
        artifact.path = source.path;
        artifact.size_bytes = source.size_bytes;
        std::size_t length = 0;
        while (length < EF_MODEL_DIGEST_HEX && source.sha256[length] != '\0') ++length;
        if (length != EF_MODEL_DIGEST_HEX) {
            return fail(error, EF_INVALID_ARGUMENT, "artifact sha256 must be 64 hex characters");
        }
        artifact.sha256.assign(source.sha256, EF_MODEL_DIGEST_HEX);
        data.artifacts.push_back(artifact);
    }
    auto copy_tensor = [](const ef_model_tensor_contract_t& source, TensorContractData* target) {
        target->dtype = source.dtype;
        target->rank = source.rank;
        for (std::uint32_t i = 0; i < EF_MAX_TENSOR_RANK; ++i) target->dimensions[i] = 0;
        const std::uint32_t count = source.rank < EF_MAX_TENSOR_RANK ? source.rank : EF_MAX_TENSOR_RANK;
        for (std::uint32_t i = 0; i < count; ++i) target->dimensions[i] = source.dimensions[i];
    };
    copy_tensor(manifest->input, &data.input);
    copy_tensor(manifest->output, &data.output);

    const ef_status_t status = validate_manifest_fields(&data, error);
    if (status != EF_OK) return status;
    data.digest = manifest_digest_hex(data);
    *out = std::move(data);
    return EF_OK;
}

std::string canonical_manifest_bytes(const ManifestData& data) {
    std::ostringstream out;
    out << "edgeflow.model.manifest.v1\n";
    out << "schema=" << EF_MODEL_MANIFEST_SCHEMA_VERSION << "\n";
    out << "model_id=" << data.model_id << "\n";
    out << "version=" << data.version << "\n";
    out << "variant=" << data.variant << "\n";
    out << "precision=" << data.precision << "\n";
    out << "backend=" << (data.backend.empty() ? "-" : data.backend) << "\n";
    out << "quality=" << (data.quality.empty() ? "-" : data.quality) << "\n";
    out << "license=" << data.license << "\n";
    out << "sbom=" << (data.sbom_ref.empty() ? "-" : data.sbom_ref) << "\n";
    out << "format=" << data.format << "\n";
    for (const ArtifactData& artifact : data.artifacts) {
        out << "artifact=" << artifact.path << ':' << artifact.size_bytes << ':'
            << artifact.sha256 << "\n";
    }
    out << "input=" << contract_line(data.input) << "\n";
    out << "output=" << contract_line(data.output) << "\n";
    out << "min_abi=" << data.min_abi_version << "\n";
    out << "min_runtime=" << data.min_runtime_major << '.' << data.min_runtime_minor
        << '.' << data.min_runtime_patch << "\n";
    out << "runtime_id=" << (data.runtime_id.empty() ? "-" : data.runtime_id) << "\n";
    out << "required_precision=" << data.required_precision << "\n";
    out << "required_backend=" << (data.required_backend.empty() ? "-" : data.required_backend) << "\n";
    out << "required_capabilities=" << data.required_capabilities << "\n";
    out << "required_ops=";
    if (data.required_ops.empty()) {
        out << "-";
    } else {
        for (std::size_t i = 0; i < data.required_ops.size(); ++i) {
            if (i != 0) out << ',';
            out << data.required_ops[i];
        }
    }
    out << "\n";
    return out.str();
}

std::string manifest_digest_hex(const ManifestData& data) {
    const std::string bytes = canonical_manifest_bytes(data);
    Sha256 hasher;
    hasher.update(bytes.data(), bytes.size());
    return hasher.hex_digest();
}

ef_status_t parse_canonical_manifest(
    const std::string& bytes,
    ManifestData* out,
    std::string* error) {
    if (out == nullptr) return fail(error, EF_INVALID_ARGUMENT, "manifest output is null");
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start < bytes.size()) {
        const std::size_t newline = bytes.find('\n', start);
        if (newline == std::string::npos) {
            return fail(error, EF_INVALID_ARGUMENT, "canonical manifest is not newline terminated");
        }
        lines.push_back(bytes.substr(start, newline - start));
        start = newline + 1;
    }
    const std::vector<std::string> keys = {
        "edgeflow.model.manifest.v1", "schema", "model_id", "version", "variant",
        "precision", "backend", "quality", "license", "sbom", "format",
        "artifact", "input", "output", "min_abi", "min_runtime", "runtime_id",
        "required_precision", "required_backend", "required_capabilities", "required_ops"};
    if (lines.size() < 17) {
        return fail(error, EF_INVALID_ARGUMENT, "canonical manifest is truncated");
    }
    if (lines[0] != keys[0]) {
        return fail(error, EF_INVALID_ARGUMENT, "canonical manifest header is invalid");
    }
    auto value_of = [&lines](std::size_t index, const std::string& expected_key,
                             std::string* value) -> bool {
        if (index >= lines.size()) return false;
        const std::string prefix = expected_key + "=";
        if (!starts_with(lines[index], prefix)) return false;
        *value = lines[index].substr(prefix.size());
        return true;
    };
    auto optional_value = [](const std::string& value) {
        return value == "-" ? std::string() : value;
    };
    ManifestData data;
    std::string text;
    std::uint64_t number = 0;
    if (!value_of(1, keys[1], &text) || text != "1") {
        return fail(error, EF_INVALID_ARGUMENT, "canonical manifest schema is invalid");
    }
    if (!value_of(2, keys[2], &data.model_id)) return fail(error, EF_INVALID_ARGUMENT, "missing model_id");
    if (!value_of(3, keys[3], &text) || !parse_i64(text, &data.version)) {
        return fail(error, EF_INVALID_ARGUMENT, "invalid version");
    }
    if (!value_of(4, keys[4], &data.variant) ||
        !value_of(5, keys[5], &data.precision)) {
        return fail(error, EF_INVALID_ARGUMENT, "missing variant fields");
    }
    if (!value_of(6, keys[6], &text)) return fail(error, EF_INVALID_ARGUMENT, "missing backend");
    data.backend = optional_value(text);
    if (!value_of(7, keys[7], &text)) return fail(error, EF_INVALID_ARGUMENT, "missing quality");
    data.quality = optional_value(text);
    if (!value_of(8, keys[8], &data.license)) return fail(error, EF_INVALID_ARGUMENT, "missing license");
    if (!value_of(9, keys[9], &text)) return fail(error, EF_INVALID_ARGUMENT, "missing sbom");
    data.sbom_ref = optional_value(text);
    if (!value_of(10, keys[10], &data.format)) return fail(error, EF_INVALID_ARGUMENT, "missing format");

    std::size_t index = 11;
    while (index < lines.size() && starts_with(lines[index], "artifact=")) {
        const std::string body = lines[index].substr(std::strlen("artifact="));
        const std::size_t last = body.rfind(':');
        if (last == std::string::npos) {
            return fail(error, EF_INVALID_ARGUMENT, "malformed artifact line");
        }
        const std::size_t middle = body.rfind(':', last - 1);
        if (middle == std::string::npos) {
            return fail(error, EF_INVALID_ARGUMENT, "malformed artifact line");
        }
        ArtifactData artifact;
        artifact.path = body.substr(0, middle);
        if (!parse_u64(body.substr(middle + 1, last - middle - 1), &artifact.size_bytes)) {
            return fail(error, EF_INVALID_ARGUMENT, "malformed artifact size");
        }
        artifact.sha256 = body.substr(last + 1);
        data.artifacts.push_back(artifact);
        ++index;
    }
    if (!value_of(index++, "input", &text) || !parse_contract(text, &data.input)) {
        return fail(error, EF_INVALID_ARGUMENT, "malformed input contract");
    }
    if (!value_of(index++, "output", &text) || !parse_contract(text, &data.output)) {
        return fail(error, EF_INVALID_ARGUMENT, "malformed output contract");
    }
    if (!value_of(index++, "min_abi", &text) || !parse_u64(text, &number) ||
        number > std::numeric_limits<std::uint32_t>::max()) {
        return fail(error, EF_INVALID_ARGUMENT, "malformed min_abi");
    }
    data.min_abi_version = static_cast<std::uint32_t>(number);
    if (!value_of(index++, "min_runtime", &text) ||
        !parse_version(text, &data.min_runtime_major, &data.min_runtime_minor, &data.min_runtime_patch)) {
        return fail(error, EF_INVALID_ARGUMENT, "malformed min_runtime");
    }
    if (!value_of(index++, "runtime_id", &text)) return fail(error, EF_INVALID_ARGUMENT, "missing runtime_id");
    data.runtime_id = optional_value(text);
    if (!value_of(index++, "required_precision", &data.required_precision)) {
        return fail(error, EF_INVALID_ARGUMENT, "missing required_precision");
    }
    if (!value_of(index++, "required_backend", &text)) {
        return fail(error, EF_INVALID_ARGUMENT, "missing required_backend");
    }
    data.required_backend = optional_value(text);
    if (!value_of(index++, "required_capabilities", &text) ||
        !parse_u64(text, &data.required_capabilities)) {
        return fail(error, EF_INVALID_ARGUMENT, "malformed required_capabilities");
    }
    if (!value_of(index++, "required_ops", &text)) {
        return fail(error, EF_INVALID_ARGUMENT, "missing required_ops");
    }
    if (text != "-") {
        std::size_t start_op = 0;
        while (true) {
            const std::size_t comma = text.find(',', start_op);
            const std::string op = comma == std::string::npos ? text.substr(start_op)
                                                              : text.substr(start_op, comma - start_op);
            if (op.empty()) return fail(error, EF_INVALID_ARGUMENT, "empty op name");
            data.required_ops.push_back(op);
            if (comma == std::string::npos) break;
            start_op = comma + 1;
        }
    }
    if (index != lines.size()) {
        return fail(error, EF_INVALID_ARGUMENT, "canonical manifest has unknown critical fields");
    }
    ef_status_t status = validate_manifest_fields(&data, error);
    if (status != EF_OK) return status;
    if (canonical_manifest_bytes(data) != bytes) {
        return fail(error, EF_INVALID_ARGUMENT, "manifest is not in canonical form");
    }
    data.digest = manifest_digest_hex(data);
    *out = std::move(data);
    return EF_OK;
}

bool tensor_contracts_equal(
    const TensorContractData& left,
    const TensorContractData& right) {
    if (left.dtype != right.dtype || left.rank != right.rank) return false;
    for (std::uint32_t i = 0; i < left.rank; ++i) {
        if (left.dimensions[i] != right.dimensions[i]) return false;
    }
    return true;
}

}  // namespace edgeflow::model
