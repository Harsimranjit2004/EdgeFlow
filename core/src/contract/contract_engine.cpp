#include "contract/contract_engine.h"

#include "model/sha256.h"
#include "runtime/runtime_capabilities.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <sstream>

namespace edgeflow::contract {

namespace {

constexpr uint32_t kSupportedDtypes[] = {EF_DTYPE_FLOAT32, EF_DTYPE_FLOAT16, EF_DTYPE_INT8,
                                         EF_DTYPE_UINT8, EF_DTYPE_INT32, EF_DTYPE_INT64,
                                         EF_DTYPE_BOOL};

size_t dtype_bytes(ef_dtype_t dtype) {
    switch (dtype) {
        case EF_DTYPE_FLOAT32: return 4;
        case EF_DTYPE_FLOAT16: return 2;
        case EF_DTYPE_INT8: return 1;
        case EF_DTYPE_UINT8: return 1;
        case EF_DTYPE_INT32: return 4;
        case EF_DTYPE_INT64: return 8;
        case EF_DTYPE_BOOL: return 1;
        default: return 0;
    }
}

bool dtype_supported(ef_dtype_t dtype) {
    for (uint32_t candidate : kSupportedDtypes) {
        if (candidate == static_cast<uint32_t>(dtype)) return true;
    }
    return false;
}

bool in_enum(uint32_t value, uint32_t lo, uint32_t hi) { return value >= lo && value <= hi; }

bool valid_count(uint32_t value, uint32_t max_value) { return value <= max_value; }

void copy_token(char* dest, size_t capacity, const char* src) {
    if (capacity == 0) return;
    std::snprintf(dest, capacity, "%s", src == nullptr ? "" : src);
}

std::string double_text(double value) {
    if (value == 0.0) value = 0.0; // normalize -0
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.17g", value);
    return buf;
}

std::string hex_encode(const unsigned char* data, uint32_t size) {
    static const char digits[] = "0123456789abcdef";
    std::string out;
    out.reserve(size * 2);
    for (uint32_t i = 0; i < size; ++i) {
        out.push_back(digits[data[i] >> 4]);
        out.push_back(digits[data[i] & 0x0f]);
    }
    return out;
}

int hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool parse_u64(const std::string& text, uint64_t* out) {
    if (text.empty()) return false;
    uint64_t value = 0;
    for (char c : text) {
        if (c < '0' || c > '9') return false;
        const uint64_t digit = static_cast<uint64_t>(c - '0');
        if (value > (std::numeric_limits<uint64_t>::max() - digit) / 10) return false;
        value = value * 10 + digit;
    }
    *out = value;
    return true;
}

bool parse_i64(const std::string& text, int64_t* out) {
    if (text.empty()) return false;
    bool negative = false;
    size_t pos = 0;
    if (text[0] == '-') {
        negative = true;
        pos = 1;
        if (pos == text.size()) return false;
    }
    uint64_t magnitude = 0;
    for (; pos < text.size(); ++pos) {
        const char c = text[pos];
        if (c < '0' || c > '9') return false;
        const uint64_t digit = static_cast<uint64_t>(c - '0');
        if (magnitude > (std::numeric_limits<uint64_t>::max() - digit) / 10) return false;
        magnitude = magnitude * 10 + digit;
    }
    if (negative) {
        if (magnitude > static_cast<uint64_t>(std::numeric_limits<int64_t>::max()) + 1ull)
            return false;
        if (magnitude == static_cast<uint64_t>(std::numeric_limits<int64_t>::max()) + 1ull) {
            *out = std::numeric_limits<int64_t>::min();
            return true;
        }
        *out = -static_cast<int64_t>(magnitude);
        return true;
    }
    if (magnitude > static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) return false;
    *out = static_cast<int64_t>(magnitude);
    return true;
}

bool parse_double(const std::string& text, double* out) {
    if (text.empty()) return false;
    char* end = nullptr;
    const double value = std::strtod(text.c_str(), &end);
    if (end == nullptr || *end != '\0') return false;
    *out = value;
    return true;
}

std::vector<std::string> split(const std::string& text, char delimiter) {
    std::vector<std::string> parts;
    std::string current;
    for (char c : text) {
        if (c == delimiter) {
            parts.push_back(current);
            current.clear();
        } else {
            current.push_back(c);
        }
    }
    parts.push_back(current);
    return parts;
}

bool compute_byte_count(ef_dtype_t dtype, const int64_t* dims, uint32_t rank, uint64_t* out) {
    const size_t elem = dtype_bytes(dtype);
    if (elem == 0 || out == nullptr) return false;
    uint64_t count = 1;
    for (uint32_t i = 0; i < rank; ++i) {
        if (dims[i] <= 0) return false;
        const uint64_t dim = static_cast<uint64_t>(dims[i]);
        if (count > std::numeric_limits<uint64_t>::max() / dim) return false;
        count *= dim;
    }
    if (count > std::numeric_limits<uint64_t>::max() / elem) return false;
    *out = count * elem;
    return true;
}

std::string tensor_line(const ef_contract_tensor_t& t) {
    std::ostringstream out;
    out << t.port_name << "|dtype=" << static_cast<int>(t.dtype)
        << "|layout=" << t.layout << "|optionality=" << t.optionality
        << "|normalization=" << t.normalization << "|semantic=" << t.semantic
        << "|bits=" << t.quantization_bits << "|flags=" << t.flags << "|rank=" << t.rank
        << "|shape_min=";
    for (uint32_t i = 0; i < t.rank; ++i) {
        if (i != 0) out << ",";
        out << t.shape_min[i];
    }
    out << "|shape_max=";
    for (uint32_t i = 0; i < t.rank; ++i) {
        if (i != 0) out << ",";
        out << t.shape_max[i];
    }
    out << "|has_bounds=" << t.has_bounds << "|value_min=" << double_text(t.value_min)
        << "|value_max=" << double_text(t.value_max);
    return out.str();
}

ef_status_t parse_tensor_line(const std::string& line, ef_contract_tensor_t* out,
                              ef_contract_error_t* error) {
    std::memset(out, 0, sizeof *out);
    out->struct_size = sizeof *out;
    out->struct_version = EF_CONTRACT_TENSOR_VERSION;
    auto parts = split(line, '|');
    if (parts.size() != 14) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                    EF_CONTRACT_ERR_INVALID_STRUCT, -1, "", "tensor",
                    "malformed tensor contract line");
    }
    copy_token(out->port_name, sizeof out->port_name, parts[0].c_str());
    if (!valid_port_name(out->port_name)) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                    EF_CONTRACT_ERR_INVALID_PORT_NAME, -1, "", "port_name",
                    "port name is not an allowlisted token");
    }
    static const char* keys[] = {"dtype", "layout", "optionality", "normalization", "semantic",
                                 "bits", "flags", "rank", "shape_min", "shape_max",
                                 "has_bounds", "value_min", "value_max"};
    for (size_t i = 1; i < parts.size(); ++i) {
        auto eq = parts[i].find('=');
        if (eq == std::string::npos) {
            return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                        EF_CONTRACT_ERR_INVALID_STRUCT, -1, "", "tensor",
                        "malformed tensor field");
        }
        const std::string key = parts[i].substr(0, eq);
        const std::string value = parts[i].substr(eq + 1);
        if (key != keys[i - 1]) {
            return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                        EF_CONTRACT_ERR_UNKNOWN_CRITICAL_FIELD, -1, "", key.c_str(),
                        "unrecognized or out-of-order tensor field");
        }
        uint64_t u = 0;
        if (key == "dtype" || key == "layout" || key == "optionality" ||
            key == "normalization" || key == "semantic" || key == "bits" ||
            key == "flags" || key == "rank" || key == "has_bounds") {
            if (!parse_u64(value, &u) || u > std::numeric_limits<uint32_t>::max()) {
                return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                            EF_CONTRACT_ERR_INVALID_STRUCT, -1, out->port_name, key.c_str(),
                            "tensor integer field is invalid");
            }
            if (key == "dtype") out->dtype = static_cast<ef_dtype_t>(u);
            else if (key == "layout") out->layout = static_cast<uint32_t>(u);
            else if (key == "optionality") out->optionality = static_cast<uint32_t>(u);
            else if (key == "normalization") out->normalization = static_cast<uint32_t>(u);
            else if (key == "semantic") out->semantic = static_cast<uint32_t>(u);
            else if (key == "bits") out->quantization_bits = static_cast<uint32_t>(u);
            else if (key == "flags") out->flags = static_cast<uint32_t>(u);
            else if (key == "rank") out->rank = static_cast<uint32_t>(u);
            else if (key == "has_bounds") out->has_bounds = static_cast<uint32_t>(u);
        } else if (key == "shape_min" || key == "shape_max") {
            if (out->rank == 0 || out->rank > EF_MAX_TENSOR_RANK) {
                return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                            EF_CONTRACT_ERR_INVALID_STRUCT, -1, out->port_name, "rank",
                            "shape bounds appear before a valid rank");
            }
            auto dims = split(value, ',');
            if (dims.size() != out->rank) {
                return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                            EF_CONTRACT_ERR_INVALID_STRUCT, -1, out->port_name, key.c_str(),
                            "shape dimension count does not match rank");
            }
            for (uint32_t i = 0; i < out->rank; ++i) {
                int64_t dim = 0;
                if (!parse_i64(dims[i], &dim)) {
                    return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                                EF_CONTRACT_ERR_INVALID_STRUCT, -1, out->port_name, key.c_str(),
                                "shape dimension is invalid");
                }
                if (key == "shape_min") out->shape_min[i] = dim;
                else out->shape_max[i] = dim;
            }
        } else {
            double d = 0;
            if (!parse_double(value, &d)) {
                return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                            EF_CONTRACT_ERR_INVALID_STRUCT, -1, out->port_name, key.c_str(),
                            "tensor numeric field is invalid");
            }
            if (key == "value_min") out->value_min = d;
            else out->value_max = d;
        }
    }
    return EF_OK;
}

}  // namespace

void clear_error(ef_contract_error_t* error) {
    if (error == nullptr) return;
    std::memset(error, 0, sizeof *error);
    error->struct_size = sizeof *error;
    error->struct_version = EF_CONTRACT_ERROR_VERSION;
    error->port_index = -1;
}

ef_status_t fail(ef_contract_error_t* error, ef_status_t status, uint32_t layer, uint32_t code,
                 int port_index, const char* port_name, const char* field, const char* message) {
    if (error != nullptr) {
        clear_error(error);
        error->status = status;
        error->layer = layer;
        error->code = code;
        error->port_index = port_index;
        if (port_name != nullptr && valid_token(port_name, EF_CONTRACT_PORT_NAME_MAX)) {
            copy_token(error->port_name, sizeof error->port_name, port_name);
        }
        if (field != nullptr) copy_token(error->field, sizeof error->field, field);
        copy_token(error->message, sizeof error->message, message);
    }
    return status;
}

bool valid_token(const char* text, size_t max_len) {
    if (text == nullptr) return false;
    const size_t len = std::strlen(text);
    if (len == 0 || len > max_len) return false;
    for (size_t i = 0; i < len; ++i) {
        const char c = text[i];
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-' || c == ':';
        if (!ok) return false;
    }
    return true;
}

bool valid_id(const char* text, size_t max_len) { return valid_token(text, max_len); }
bool valid_port_name(const char* text) {
    return valid_token(text, EF_CONTRACT_PORT_NAME_MAX);
}

bool valid_digest_hex(const char* text) {
    if (text == nullptr || std::strlen(text) != EF_CONTRACT_DIGEST_HEX) return false;
    for (size_t i = 0; i < EF_CONTRACT_DIGEST_HEX; ++i) {
        if (hex_nibble(text[i]) < 0) return false;
    }
    return true;
}

std::string sha256_hex(const std::string& bytes) {
    model::Sha256 hasher;
    hasher.update(bytes.data(), bytes.size());
    return hasher.hex_digest();
}

ef_status_t validate_contract(const ef_contract_t* contract, ef_contract_error_t* error) {
    clear_error(error);
    if (contract == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                    EF_CONTRACT_ERR_INVALID_STRUCT, -1, "", "contract",
                    "contract pointer is null");
    }
    /* Layer 1: structure/schema. */
    if (contract->struct_size != sizeof(ef_contract_t) ||
        contract->struct_version != EF_CONTRACT_VERSION) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                    EF_CONTRACT_ERR_INVALID_STRUCT, -1, "", "struct_version",
                    "contract struct size/version mismatch");
    }
    if (contract->schema_version != EF_CONTRACT_SCHEMA_VERSION) {
        return fail(error, EF_NOT_SUPPORTED, EF_CONTRACT_LAYER_STRUCTURE,
                    EF_CONTRACT_ERR_INVALID_SCHEMA_VERSION, -1, "", "schema_version",
                    "unsupported contract schema version");
    }
    if (contract->flags != 0) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                    EF_CONTRACT_ERR_INVALID_FLAGS, -1, "", "flags",
                    "contract flags must be zero");
    }
    if (!valid_id(contract->contract_id, EF_CONTRACT_ID_MAX)) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                    EF_CONTRACT_ERR_INVALID_CONTRACT_ID, -1, "", "contract_id",
                    "contract id is not an allowlisted token");
    }
    if (contract->contract_version == 0) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                    EF_CONTRACT_ERR_INVALID_VERSION, -1, "", "contract_version",
                    "contract version must be nonzero");
    }
    if (contract->app_metadata_size > EF_CONTRACT_MAX_METADATA_BYTES) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                    EF_CONTRACT_ERR_INVALID_METADATA, -1, "", "app_metadata_size",
                    "app metadata exceeds bound");
    }
    if (contract->metadata_namespace[0] != '\0' &&
        !valid_token(contract->metadata_namespace, EF_CONTRACT_NAMESPACE_MAX)) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                    EF_CONTRACT_ERR_INVALID_METADATA, -1, "", "metadata_namespace",
                    "metadata namespace is not a namespaced token");
    }
    if (contract->app_metadata_size > 0 && contract->metadata_namespace[0] == '\0') {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                    EF_CONTRACT_ERR_INVALID_METADATA, -1, "", "metadata_namespace",
                    "metadata requires a namespaced identifier");
    }
    if (!valid_count(contract->input_count, EF_CONTRACT_MAX_PORTS) ||
        !valid_count(contract->output_count, EF_CONTRACT_MAX_PORTS) ||
        contract->input_count + contract->output_count == 0) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                    EF_CONTRACT_ERR_PORT_COUNT, -1, "", "port_count",
                    "contract port counts are out of bounds");
    }
    auto validate_ports_structure = [&](const ef_contract_tensor_t* tensors, uint32_t count,
                                        const char* side) -> ef_status_t {
        std::set<std::string> names;
        for (uint32_t i = 0; i < count; ++i) {
            const auto& t = tensors[i];
            if (t.struct_size != sizeof(ef_contract_tensor_t) ||
                t.struct_version != EF_CONTRACT_TENSOR_VERSION || t.reserved0 != 0) {
                return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                            EF_CONTRACT_ERR_INVALID_STRUCT, static_cast<int>(i), "", side,
                            "tensor contract struct size/version mismatch");
            }
            if (!valid_port_name(t.port_name)) {
                return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                            EF_CONTRACT_ERR_INVALID_PORT_NAME, static_cast<int>(i), "", "port_name",
                            "port name is not an allowlisted token");
            }
            if (!names.insert(t.port_name).second) {
                return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                            EF_CONTRACT_ERR_DUPLICATE_PORT, static_cast<int>(i), t.port_name,
                            "port_name", "duplicate port name");
            }
            if ((t.flags & ~EF_CONTRACT_TENSOR_FLAG_ALLOW_MASK) != 0) {
                return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                            EF_CONTRACT_ERR_INVALID_FLAGS, static_cast<int>(i), t.port_name,
                            "flags", "unknown tensor flags");
            }
        }
        return EF_OK;
    };
    ef_status_t status = validate_ports_structure(contract->inputs, contract->input_count, "input");
    if (status != EF_OK) return status;
    status = validate_ports_structure(contract->outputs, contract->output_count, "output");
    if (status != EF_OK) return status;

    /* Layer 2: static types, ranks, shapes, layouts and declared constraints. */
    auto validate_tensor_static = [&](const ef_contract_tensor_t& t, int index,
                                      const char* side) -> ef_status_t {
        if (!dtype_supported(t.dtype)) {
            return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STATIC_TYPES,
                        EF_CONTRACT_ERR_INVALID_DTYPE, index, t.port_name, "dtype",
                        "unsupported tensor dtype");
        }
        if (t.rank == 0 || t.rank > EF_MAX_TENSOR_RANK) {
            return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STATIC_TYPES,
                        EF_CONTRACT_ERR_INVALID_RANK, index, t.port_name, "rank",
                        "tensor rank out of supported bounds");
        }
        if (!in_enum(t.layout, EF_CONTRACT_LAYOUT_NCHW, EF_CONTRACT_LAYOUT_FLAT)) {
            return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STATIC_TYPES,
                        EF_CONTRACT_ERR_INVALID_LAYOUT, index, t.port_name, "layout",
                        "tensor layout must be explicitly declared");
        }
        if (!in_enum(t.optionality, EF_CONTRACT_OPTIONALITY_REQUIRED,
                     EF_CONTRACT_OPTIONALITY_OPTIONAL)) {
            return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STATIC_TYPES,
                        EF_CONTRACT_ERR_INVALID_OPTIONALITY, index, t.port_name, "optionality",
                        "tensor optionality must be explicitly declared");
        }
        if (!in_enum(t.normalization, EF_CONTRACT_NORMALIZATION_NONE,
                     EF_CONTRACT_NORMALIZATION_AFFINE_DECLARED)) {
            return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STATIC_TYPES,
                        EF_CONTRACT_ERR_INVALID_NORMALIZATION, index, t.port_name, "normalization",
                        "tensor normalization must be explicitly declared");
        }
        if (!in_enum(t.semantic, EF_CONTRACT_SEMANTIC_GENERIC,
                     EF_CONTRACT_SEMANTIC_STATISTICS)) {
            return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STATIC_TYPES,
                        EF_CONTRACT_ERR_INVALID_SEMANTIC, index, t.port_name, "semantic",
                        "tensor semantic must be explicitly declared");
        }
        uint32_t required_bits = 0;
        switch (t.dtype) {
            case EF_DTYPE_FLOAT32: required_bits = 32; break;
            case EF_DTYPE_FLOAT16: required_bits = 16; break;
            case EF_DTYPE_INT8:
            case EF_DTYPE_UINT8: required_bits = 8; break;
            case EF_DTYPE_INT32: required_bits = 32; break;
            case EF_DTYPE_INT64: required_bits = 64; break;
            case EF_DTYPE_BOOL: required_bits = 0; break;
            default: required_bits = 0; break;
        }
        if (t.quantization_bits != 0 && t.quantization_bits != required_bits) {
            return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STATIC_TYPES,
                        EF_CONTRACT_ERR_INVALID_PRECISION, index, t.port_name,
                        "quantization_bits", "precision bits do not match dtype");
        }
        if ((t.flags & EF_CONTRACT_TENSOR_FLAG_REQUIRE_FINITE) != 0 &&
            t.dtype != EF_DTYPE_FLOAT32 && t.dtype != EF_DTYPE_INT32 &&
            t.dtype != EF_DTYPE_UINT8) {
            return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STATIC_TYPES,
                        EF_CONTRACT_ERR_INVALID_FLAGS, index, t.port_name, "flags",
                        "finite/bounds checks are unsupported for this dtype");
        }
        for (uint32_t d = 0; d < EF_MAX_TENSOR_RANK; ++d) {
            if (d < t.rank) {
                if (t.shape_min[d] <= 0 || t.shape_max[d] <= 0 ||
                    t.shape_min[d] > t.shape_max[d] ||
                    t.shape_max[d] > static_cast<int64_t>(EF_CONTRACT_MAX_DIMENSION)) {
                    return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STATIC_TYPES,
                                EF_CONTRACT_ERR_INVALID_SHAPE_BOUNDS, index, t.port_name,
                                "shape_bounds", "shape bounds are invalid or unbounded");
                }
            } else if (t.shape_min[d] != 0 || t.shape_max[d] != 0) {
                return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STATIC_TYPES,
                            EF_CONTRACT_ERR_INVALID_SHAPE_BOUNDS, index, t.port_name,
                            "shape_bounds", "shape entries beyond rank must be zero");
            }
        }
        uint64_t max_bytes = 0;
        if (!compute_byte_count(t.dtype, t.shape_max, t.rank, &max_bytes)) {
            return fail(error, EF_QUOTA, EF_CONTRACT_LAYER_STATIC_TYPES,
                        EF_CONTRACT_ERR_BOUNDS_OVERFLOW, index, t.port_name, "shape_bounds",
                        "maximum tensor byte bound overflows");
        }
        if (t.has_bounds != 0 && t.has_bounds != 1) {
            return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STATIC_TYPES,
                        EF_CONTRACT_ERR_INVALID_BOUNDS, index, t.port_name, "has_bounds",
                        "bounds flag must be zero or one");
        }
        if (t.has_bounds == 1) {
            if (t.dtype != EF_DTYPE_FLOAT32 && t.dtype != EF_DTYPE_INT32 &&
                t.dtype != EF_DTYPE_UINT8) {
                return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STATIC_TYPES,
                            EF_CONTRACT_ERR_INVALID_BOUNDS, index, t.port_name, "bounds",
                            "value bounds are unsupported for this dtype");
            }
            if (!std::isfinite(t.value_min) || !std::isfinite(t.value_max) ||
                t.value_min > t.value_max) {
                return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STATIC_TYPES,
                            EF_CONTRACT_ERR_INVALID_BOUNDS, index, t.port_name, "bounds",
                            "value bounds must be finite and ordered");
            }
        }
        (void)side;
        return EF_OK;
    };
    for (uint32_t i = 0; i < contract->input_count; ++i) {
        status = validate_tensor_static(contract->inputs[i], static_cast<int>(i), "input");
        if (status != EF_OK) return status;
    }
    for (uint32_t i = 0; i < contract->output_count; ++i) {
        status = validate_tensor_static(contract->outputs[i], static_cast<int>(i), "output");
        if (status != EF_OK) return status;
    }
    return EF_OK;
}

std::string canonical_contract_text(const ef_contract_t& contract) {
    std::ostringstream out;
    out << "edgeflow.contract.v1\n";
    out << "id=" << contract.contract_id << "\n";
    out << "version=" << contract.contract_version << "\n";
    out << "schema=" << contract.schema_version << "\n";
    out << "flags=" << contract.flags << "\n";
    out << "namespace=" << contract.metadata_namespace << "\n";
    out << "metadata="
        << (contract.app_metadata_size == 0
                ? std::string("-")
                : hex_encode(contract.app_metadata, contract.app_metadata_size))
        << "\n";
    out << "inputs=" << contract.input_count << "\n";
    for (uint32_t i = 0; i < contract.input_count; ++i) {
        out << "input=" << tensor_line(contract.inputs[i]) << "\n";
    }
    out << "outputs=" << contract.output_count << "\n";
    for (uint32_t i = 0; i < contract.output_count; ++i) {
        out << "output=" << tensor_line(contract.outputs[i]) << "\n";
    }
    return out.str();
}

std::string contract_digest_hex(const ef_contract_t& contract) {
    return sha256_hex(canonical_contract_text(contract));
}

ef_status_t serialize_contract(const ef_contract_t* contract, char* out_text, size_t capacity,
                               size_t* out_length, ef_contract_error_t* error) {
    ef_status_t status = validate_contract(contract, error);
    if (status != EF_OK) return status;
    if (out_text == nullptr || out_length == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                    EF_CONTRACT_ERR_INVALID_STRUCT, -1, "", "text",
                    "serialization output pointer is null");
    }
    const std::string text = canonical_contract_text(*contract);
    *out_length = text.size();
    if (capacity < text.size() + 1) {
        return fail(error, EF_QUOTA, EF_CONTRACT_LAYER_STRUCTURE,
                    EF_CONTRACT_ERR_INVALID_STRUCT, -1, "", "capacity",
                    "serialization buffer is too small");
    }
    std::memcpy(out_text, text.data(), text.size());
    out_text[text.size()] = '\0';
    return EF_OK;
}

ef_status_t deserialize_contract(const char* text, size_t length, ef_contract_t* out_contract,
                                 ef_contract_error_t* error) {
    clear_error(error);
    if (out_contract == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                    EF_CONTRACT_ERR_INVALID_STRUCT, -1, "", "contract",
                    "output contract pointer is null");
    }
    std::memset(out_contract, 0, sizeof *out_contract);
    out_contract->struct_size = sizeof *out_contract;
    out_contract->struct_version = EF_CONTRACT_VERSION;
    if (text == nullptr || length == 0 || length > EF_CONTRACT_MAX_TEXT_BYTES) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                    EF_CONTRACT_ERR_INVALID_STRUCT, -1, "", "text",
                    "contract text is empty or oversize");
    }
    std::string body(text, length);
    auto lines = split(body, '\n');
    if (lines.empty() || lines[0] != "edgeflow.contract.v1") {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                    EF_CONTRACT_ERR_INVALID_STRUCT, -1, "", "header",
                    "missing or unsupported contract header");
    }
    std::map<std::string, std::string> fields;
    std::vector<std::string> input_lines;
    std::vector<std::string> output_lines;
    size_t expected_inputs = 0;
    size_t expected_outputs = 0;
    bool reading_inputs = false;
    bool reading_outputs = false;
    for (size_t i = 1; i < lines.size(); ++i) {
        const std::string& line = lines[i];
        if (line.empty()) {
            if (i + 1 == lines.size()) continue;
            return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                        EF_CONTRACT_ERR_INVALID_STRUCT, -1, "", "text", "blank contract line");
        }
        if (line.rfind("opt.", 0) == 0) {
            auto eq = line.find('=');
            if (eq == std::string::npos || eq == 4) {
                return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                            EF_CONTRACT_ERR_UNKNOWN_CRITICAL_FIELD, -1, "", "opt",
                            "malformed optional field line");
            }
            continue; // additive optional fields are ignored by schema v1
        }
        auto eq = line.find('=');
        if (eq == std::string::npos) {
            return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                        EF_CONTRACT_ERR_UNKNOWN_CRITICAL_FIELD, -1, "", "line",
                        "unrecognized critical contract line");
        }
        const std::string key = line.substr(0, eq);
        const std::string value = line.substr(eq + 1);
        if (key == "input") {
            if (!reading_inputs || output_lines.size() > 0) {
                return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                            EF_CONTRACT_ERR_INVALID_STRUCT, -1, "", "inputs",
                            "input entry outside input section or wrong order");
            }
            input_lines.push_back(value);
            if (input_lines.size() > expected_inputs) {
                return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                            EF_CONTRACT_ERR_PORT_COUNT, -1, "", "inputs",
                            "more input entries than declared");
            }
            continue;
        }
        if (key == "output") {
            if (!reading_outputs) {
                return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                            EF_CONTRACT_ERR_INVALID_STRUCT, -1, "", "outputs",
                            "output entry before output section");
            }
            output_lines.push_back(value);
            if (output_lines.size() > expected_outputs) {
                return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                            EF_CONTRACT_ERR_PORT_COUNT, -1, "", "outputs",
                            "more output entries than declared");
            }
            continue;
        }
        static const std::set<std::string> known = {"id",          "version", "schema",
                                                     "flags",       "namespace", "metadata",
                                                     "inputs",      "outputs"};
        if (!known.count(key)) {
            return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                        EF_CONTRACT_ERR_UNKNOWN_CRITICAL_FIELD, -1, "", key.c_str(),
                        "unrecognized critical contract field");
        }
        if (fields.count(key)) {
            return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                        EF_CONTRACT_ERR_INVALID_STRUCT, -1, "", key.c_str(),
                        "duplicate contract field");
        }
        fields[key] = value;
        if (key == "inputs") {
            uint64_t count = 0;
            if (!parse_u64(value, &count) || count > EF_CONTRACT_MAX_PORTS) {
                return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                            EF_CONTRACT_ERR_PORT_COUNT, -1, "", "inputs",
                            "input count is invalid");
            }
            expected_inputs = static_cast<size_t>(count);
            reading_inputs = true;
        } else if (key == "outputs") {
            if (!reading_inputs) {
                return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                            EF_CONTRACT_ERR_INVALID_STRUCT, -1, "", "outputs",
                            "outputs section appears before inputs");
            }
            uint64_t count = 0;
            if (!parse_u64(value, &count) || count > EF_CONTRACT_MAX_PORTS) {
                return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                            EF_CONTRACT_ERR_PORT_COUNT, -1, "", "outputs",
                            "output count is invalid");
            }
            reading_inputs = false;
            reading_outputs = true;
            expected_outputs = static_cast<size_t>(count);
        }
    }
    for (const char* key : {"id", "version", "schema", "flags", "namespace", "metadata", "inputs",
                            "outputs"}) {
        if (!fields.count(key)) {
            return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                        EF_CONTRACT_ERR_INVALID_STRUCT, -1, "", key,
                        "required contract field missing");
        }
    }
    if (input_lines.size() != expected_inputs || output_lines.size() != expected_outputs) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                    EF_CONTRACT_ERR_PORT_COUNT, -1, "", "inputs",
                    "declared port count does not match entries");
    }
    if (!valid_id(fields["id"].c_str(), EF_CONTRACT_ID_MAX)) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                    EF_CONTRACT_ERR_INVALID_CONTRACT_ID, -1, "", "id", "contract id is invalid");
    }
    copy_token(out_contract->contract_id, sizeof out_contract->contract_id, fields["id"].c_str());
    uint64_t u = 0;
    if (!parse_u64(fields["version"], &u)) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                    EF_CONTRACT_ERR_INVALID_VERSION, -1, "", "version",
                    "contract version is invalid");
    }
    out_contract->contract_version = u;
    if (!parse_u64(fields["schema"], &u) || u > std::numeric_limits<uint32_t>::max()) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                    EF_CONTRACT_ERR_INVALID_SCHEMA_VERSION, -1, "", "schema",
                    "contract schema version is invalid");
    }
    out_contract->schema_version = static_cast<uint32_t>(u);
    if (!parse_u64(fields["flags"], &u) || u > std::numeric_limits<uint32_t>::max()) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                    EF_CONTRACT_ERR_INVALID_FLAGS, -1, "", "flags", "contract flags are invalid");
    }
    out_contract->flags = static_cast<uint32_t>(u);
    if (fields["namespace"].size() > EF_CONTRACT_NAMESPACE_MAX) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                    EF_CONTRACT_ERR_INVALID_METADATA, -1, "", "namespace",
                    "metadata namespace is oversize");
    }
    copy_token(out_contract->metadata_namespace, sizeof out_contract->metadata_namespace,
               fields["namespace"].c_str());
    if (fields["metadata"] != "-") {
        if (fields["metadata"].size() % 2 != 0 ||
            fields["metadata"].size() / 2 > EF_CONTRACT_MAX_METADATA_BYTES) {
            return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                        EF_CONTRACT_ERR_INVALID_METADATA, -1, "", "metadata",
                        "metadata encoding is invalid or oversize");
        }
        out_contract->app_metadata_size = static_cast<uint32_t>(fields["metadata"].size() / 2);
        for (uint32_t i = 0; i < out_contract->app_metadata_size; ++i) {
            const int hi = hex_nibble(fields["metadata"][i * 2]);
            const int lo = hex_nibble(fields["metadata"][i * 2 + 1]);
            if (hi < 0 || lo < 0) {
                return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STRUCTURE,
                            EF_CONTRACT_ERR_INVALID_METADATA, -1, "", "metadata",
                            "metadata hex encoding is invalid");
            }
            out_contract->app_metadata[i] = static_cast<unsigned char>((hi << 4) | lo);
        }
    }
    out_contract->input_count = static_cast<uint32_t>(expected_inputs);
    out_contract->output_count = static_cast<uint32_t>(expected_outputs);
    for (size_t i = 0; i < input_lines.size(); ++i) {
        ef_status_t status = parse_tensor_line(input_lines[i], &out_contract->inputs[i], error);
        if (status != EF_OK) return status;
    }
    for (size_t i = 0; i < output_lines.size(); ++i) {
        ef_status_t status = parse_tensor_line(output_lines[i], &out_contract->outputs[i], error);
        if (status != EF_OK) return status;
    }
    ef_status_t status = validate_contract(out_contract, error);
    if (status != EF_OK) {
        std::memset(out_contract, 0, sizeof *out_contract);
        out_contract->struct_size = sizeof *out_contract;
        out_contract->struct_version = EF_CONTRACT_VERSION;
        return status;
    }
    return EF_OK;
}

ef_status_t validate_contract_runtime(const ef_contract_t* contract,
                                      const ef_runtime_capabilities_t* capabilities,
                                      ef_contract_error_t* error) {
    ef_status_t status = validate_contract(contract, error);
    if (status != EF_OK) return status;
    clear_error(error);
    if (capabilities == nullptr || capabilities->struct_size != sizeof(*capabilities) ||
        capabilities->struct_version != EF_RUNTIME_CAPABILITIES_VERSION ||
        capabilities->flags != 0 || !valid_digest_hex(capabilities->snapshot_key)) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_RUNTIME_COMPAT,
                    EF_CONTRACT_ERR_RUNTIME_SNAPSHOT_INVALID, -1, "", "capabilities",
                    "runtime capability snapshot is invalid or unfinalized");
    }
    ef_runtime_capabilities_t copy = *capabilities;
    std::string finalize_error;
    if (runtime::finalize_capabilities(&copy, &finalize_error) != EF_OK ||
        std::strcmp(copy.snapshot_key, capabilities->snapshot_key) != 0) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_RUNTIME_COMPAT,
                    EF_CONTRACT_ERR_RUNTIME_SNAPSHOT_INVALID, -1, "", "capabilities",
                    "runtime capability snapshot failed validation or is unfinalized");
    }
    auto check_tensor = [&](const ef_contract_tensor_t& tensor, int index) -> ef_status_t {
        if (capabilities->supported_dtype_count == 0) {
            return fail(error, EF_NOT_SUPPORTED, EF_CONTRACT_LAYER_RUNTIME_COMPAT,
                        EF_CONTRACT_ERR_RUNTIME_UNKNOWN_CAPABILITY, index, tensor.port_name,
                        "supported_dtypes", "runtime capability is unknown (probe-needed)");
        }
        bool dtype_found = false;
        for (uint32_t i = 0; i < capabilities->supported_dtype_count; ++i) {
            if (capabilities->supported_dtypes[i] == tensor.dtype) {
                dtype_found = true;
                break;
            }
        }
        if (!dtype_found) {
            return fail(error, EF_NOT_SUPPORTED, EF_CONTRACT_LAYER_RUNTIME_COMPAT,
                        EF_CONTRACT_ERR_RUNTIME_UNSUPPORTED_DTYPE, index, tensor.port_name,
                        "dtype", "runtime does not support the contract dtype");
        }
        if (capabilities->supported_precision_count == 0) {
            return fail(error, EF_NOT_SUPPORTED, EF_CONTRACT_LAYER_RUNTIME_COMPAT,
                        EF_CONTRACT_ERR_RUNTIME_UNKNOWN_CAPABILITY, index, tensor.port_name,
                        "supported_precisions", "runtime precision capability is unknown");
        }
        std::vector<const char*> accepted;
        switch (tensor.dtype) {
            case EF_DTYPE_FLOAT32: accepted = {"fp32", "float32", "f32"}; break;
            case EF_DTYPE_FLOAT16: accepted = {"fp16", "float16", "f16"}; break;
            case EF_DTYPE_INT8: accepted = {"int8"}; break;
            case EF_DTYPE_UINT8: accepted = {"uint8"}; break;
            case EF_DTYPE_INT32: accepted = {"int32"}; break;
            case EF_DTYPE_INT64: accepted = {"int64"}; break;
            case EF_DTYPE_BOOL: accepted = {"bool"}; break;
            default: break;
        }
        bool precision_found = false;
        for (uint32_t i = 0; i < capabilities->supported_precision_count; ++i) {
            for (const char* token : accepted) {
                if (std::strcmp(capabilities->supported_precisions[i], token) == 0) {
                    precision_found = true;
                    break;
                }
            }
            if (precision_found) break;
        }
        if (!precision_found) {
            return fail(error, EF_NOT_SUPPORTED, EF_CONTRACT_LAYER_RUNTIME_COMPAT,
                        EF_CONTRACT_ERR_RUNTIME_UNSUPPORTED_PRECISION, index, tensor.port_name,
                        "supported_precisions", "runtime does not support the dtype precision");
        }
        return EF_OK;
    };
    for (uint32_t i = 0; i < contract->input_count; ++i) {
        status = check_tensor(contract->inputs[i], static_cast<int>(i));
        if (status != EF_OK) return status;
    }
    for (uint32_t i = 0; i < contract->output_count; ++i) {
        status = check_tensor(contract->outputs[i], static_cast<int>(i));
        if (status != EF_OK) return status;
    }
    return EF_OK;
}

namespace {

struct BindingCheck {
    const ef_contract_bound_value_t* binding = nullptr;
    int contract_index = -1;
};

ef_status_t validate_one_value(const ef_contract_tensor_t& tensor,
                               const ef_contract_bound_value_t& binding, int index,
                               ef_contract_error_t* error) {
    if (binding.tensor == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_INSTANCE_VALUES,
                    EF_CONTRACT_ERR_VALUE_TENSOR_INVALID, index, tensor.port_name, "tensor",
                    "present value requires a tensor descriptor");
    }
    const ef_tensor_desc_t* desc = binding.tensor;
    if (desc->struct_size != sizeof(*desc) ||
        desc->struct_version != EF_TENSOR_DESC_VERSION) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_INSTANCE_VALUES,
                    EF_CONTRACT_ERR_VALUE_TENSOR_INVALID, index, tensor.port_name, "tensor",
                    "tensor descriptor struct size/version mismatch");
    }
    if (!dtype_supported(desc->dtype) ||
        !in_enum(binding.layout, EF_CONTRACT_LAYOUT_NCHW, EF_CONTRACT_LAYOUT_FLAT)) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_INSTANCE_VALUES,
                    EF_CONTRACT_ERR_VALUE_TENSOR_INVALID, index, tensor.port_name, "layout",
                    "value dtype/layout is invalid");
    }
    if (desc->dtype != tensor.dtype) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STATIC_TYPES,
                    EF_CONTRACT_ERR_VALUE_DTYPE_MISMATCH, index, tensor.port_name, "dtype",
                    "value dtype does not match contract");
    }
    if (desc->rank != tensor.rank || desc->rank == 0 || desc->rank > EF_MAX_TENSOR_RANK) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STATIC_TYPES,
                    EF_CONTRACT_ERR_VALUE_RANK_MISMATCH, index, tensor.port_name, "rank",
                    "value rank does not match contract");
    }
    if (binding.layout != tensor.layout) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STATIC_TYPES,
                    EF_CONTRACT_ERR_VALUE_LAYOUT_MISMATCH, index, tensor.port_name, "layout",
                    "value layout does not match contract (declare a conversion operation)");
    }
    int64_t dims[EF_MAX_TENSOR_RANK] = {};
    for (uint32_t d = 0; d < tensor.rank; ++d) {
        if (desc->shape[d] <= 0) {
            return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_STATIC_TYPES,
                        EF_CONTRACT_ERR_VALUE_SHAPE_MISMATCH, index, tensor.port_name, "shape",
                        "value shape contains a non-positive dimension");
        }
        dims[d] = desc->shape[d];
        if (dims[d] < tensor.shape_min[d] || dims[d] > tensor.shape_max[d]) {
            return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_INSTANCE_VALUES,
                        tensor.shape_min[d] == tensor.shape_max[d]
                            ? EF_CONTRACT_ERR_VALUE_SHAPE_MISMATCH
                            : EF_CONTRACT_ERR_VALUE_DYNAMIC_OUT_OF_BOUNDS,
                        index, tensor.port_name, "shape",
                        "value shape is outside declared contract bounds");
        }
    }
    uint64_t expected_bytes = 0;
    if (!compute_byte_count(tensor.dtype, dims, tensor.rank, &expected_bytes)) {
        return fail(error, EF_QUOTA, EF_CONTRACT_LAYER_INSTANCE_VALUES,
                    EF_CONTRACT_ERR_VALUE_BYTE_LENGTH, index, tensor.port_name, "byte_length",
                    "value byte length overflows");
    }
    if (desc->data_size != expected_bytes) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_INSTANCE_VALUES,
                    EF_CONTRACT_ERR_VALUE_BYTE_LENGTH, index, tensor.port_name, "byte_length",
                    "value byte length does not match contract shape/dtype");
    }
    if (expected_bytes > 0 && desc->data == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_INSTANCE_VALUES,
                    EF_CONTRACT_ERR_VALUE_TENSOR_INVALID, index, tensor.port_name, "data",
                    "value data pointer is null");
    }
    const bool require_finite =
        (tensor.flags & EF_CONTRACT_TENSOR_FLAG_REQUIRE_FINITE) != 0;
    if (require_finite || tensor.has_bounds == 1) {
        if (tensor.dtype == EF_DTYPE_FLOAT32) {
            const float* values = static_cast<const float*>(desc->data);
            const size_t count = static_cast<size_t>(expected_bytes / sizeof(float));
            for (size_t i = 0; i < count; ++i) {
                if (!std::isfinite(values[i])) {
                    return fail(error, EF_INVALID_ARGUMENT,
                                EF_CONTRACT_LAYER_INSTANCE_VALUES,
                                EF_CONTRACT_ERR_VALUE_NON_FINITE, index, tensor.port_name,
                                "data", "value contains a non-finite number");
                }
                if (tensor.has_bounds == 1 &&
                    (values[i] < tensor.value_min || values[i] > tensor.value_max)) {
                    return fail(error, EF_INVALID_ARGUMENT,
                                EF_CONTRACT_LAYER_INSTANCE_VALUES,
                                EF_CONTRACT_ERR_VALUE_OUT_OF_BOUNDS, index, tensor.port_name,
                                "bounds", "value is outside declared bounds");
                }
            }
        } else if (tensor.dtype == EF_DTYPE_INT32) {
            const int32_t* values = static_cast<const int32_t*>(desc->data);
            const size_t count = static_cast<size_t>(expected_bytes / sizeof(int32_t));
            for (size_t i = 0; i < count; ++i) {
                if (tensor.has_bounds == 1 &&
                    (static_cast<double>(values[i]) < tensor.value_min ||
                     static_cast<double>(values[i]) > tensor.value_max)) {
                    return fail(error, EF_INVALID_ARGUMENT,
                                EF_CONTRACT_LAYER_INSTANCE_VALUES,
                                EF_CONTRACT_ERR_VALUE_OUT_OF_BOUNDS, index, tensor.port_name,
                                "bounds", "value is outside declared bounds");
                }
            }
        } else if (tensor.dtype == EF_DTYPE_UINT8) {
            const uint8_t* values = static_cast<const uint8_t*>(desc->data);
            const size_t count = static_cast<size_t>(expected_bytes);
            for (size_t i = 0; i < count; ++i) {
                if (tensor.has_bounds == 1 &&
                    (static_cast<double>(values[i]) < tensor.value_min ||
                     static_cast<double>(values[i]) > tensor.value_max)) {
                    return fail(error, EF_INVALID_ARGUMENT,
                                EF_CONTRACT_LAYER_INSTANCE_VALUES,
                                EF_CONTRACT_ERR_VALUE_OUT_OF_BOUNDS, index, tensor.port_name,
                                "bounds", "value is outside declared bounds");
                }
            }
        }
    }
    return EF_OK;
}

}  // namespace

ef_status_t validate_contract_values(const ef_contract_t* contract,
                                     const ef_contract_bound_value_t* values,
                                     uint32_t value_count, bool outputs,
                                     ef_contract_error_t* error) {
    ef_status_t status = validate_contract(contract, error);
    if (status != EF_OK) return status;
    clear_error(error);
    const ef_contract_tensor_t* ports = outputs ? contract->outputs : contract->inputs;
    const uint32_t port_count = outputs ? contract->output_count : contract->input_count;
    if (value_count > 0 && values == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_INSTANCE_VALUES,
                    EF_CONTRACT_ERR_VALUE_STRUCT, -1, "", "values",
                    "value binding array is null");
    }
    std::map<std::string, int> port_index_by_name;
    for (uint32_t i = 0; i < port_count; ++i) port_index_by_name[ports[i].port_name] = static_cast<int>(i);
    std::map<std::string, const ef_contract_bound_value_t*> bindings;
    for (uint32_t i = 0; i < value_count; ++i) {
        const auto& binding = values[i];
        if (binding.struct_size != sizeof(binding) ||
            binding.struct_version != EF_CONTRACT_BOUND_VALUE_VERSION || binding.flags != 0 ||
            (binding.present != 0 && binding.present != 1)) {
            return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_INSTANCE_VALUES,
                        EF_CONTRACT_ERR_VALUE_STRUCT, static_cast<int>(i), "", "binding",
                        "value binding struct is invalid");
        }
        if (!valid_port_name(binding.port_name)) {
            return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_INSTANCE_VALUES,
                        EF_CONTRACT_ERR_VALUE_STRUCT, static_cast<int>(i), "", "port_name",
                        "value binding port name is invalid");
        }
        if (!port_index_by_name.count(binding.port_name)) {
            return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_INSTANCE_VALUES,
                        EF_CONTRACT_ERR_VALUE_UNKNOWN_PORT, static_cast<int>(i), "",
                        "port_name", "value binding names an unknown contract port");
        }
        if (bindings.count(binding.port_name)) {
            return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_INSTANCE_VALUES,
                        EF_CONTRACT_ERR_VALUE_DUPLICATE_PORT, static_cast<int>(i),
                        binding.port_name, "port_name", "duplicate value binding port");
        }
        bindings[binding.port_name] = &binding;
    }
    for (uint32_t i = 0; i < port_count; ++i) {
        const auto& tensor = ports[i];
        auto it = bindings.find(tensor.port_name);
        if (it == bindings.end() || it->second->present == 0) {
            if (tensor.optionality == EF_CONTRACT_OPTIONALITY_REQUIRED) {
                const uint32_t code = outputs ? EF_CONTRACT_ERR_OUTPUT_MISSING
                                              : EF_CONTRACT_ERR_VALUE_MISSING;
                return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_INSTANCE_VALUES, code,
                            static_cast<int>(i), tensor.port_name, "present",
                            outputs ? "required output is missing" : "required input is missing");
            }
            continue;
        }
        status = validate_one_value(tensor, *it->second, static_cast<int>(i), error);
        if (status != EF_OK) return status;
    }
    return EF_OK;
}

bool tensors_semantically_equal(const ef_contract_tensor_t& a, const ef_contract_tensor_t& b) {
    if (std::strcmp(a.port_name, b.port_name) != 0 || a.dtype != b.dtype ||
        a.layout != b.layout || a.optionality != b.optionality ||
        a.normalization != b.normalization || a.semantic != b.semantic ||
        a.quantization_bits != b.quantization_bits || a.flags != b.flags || a.rank != b.rank ||
        a.has_bounds != b.has_bounds || a.value_min != b.value_min ||
        a.value_max != b.value_max) {
        return false;
    }
    for (uint32_t i = 0; i < EF_MAX_TENSOR_RANK; ++i) {
        if (a.shape_min[i] != b.shape_min[i] || a.shape_max[i] != b.shape_max[i]) return false;
    }
    return true;
}

bool tensor_lists_equal(const ef_contract_tensor_t* a, uint32_t a_count,
                        const ef_contract_tensor_t* b, uint32_t b_count) {
    if (a_count != b_count) return false;
    for (uint32_t i = 0; i < a_count; ++i) {
        if (!tensors_semantically_equal(a[i], b[i])) return false;
    }
    return true;
}

bool tensor_lists_chain_compatible(const ef_contract_tensor_t* provided, uint32_t provided_count,
                                   const ef_contract_tensor_t* required, uint32_t required_count) {
    if (provided_count != required_count) return false;
    for (uint32_t i = 0; i < provided_count; ++i) {
        const auto& p = provided[i];
        const auto& r = required[i];
        if (std::strcmp(p.port_name, r.port_name) != 0 || p.dtype != r.dtype ||
            p.layout != r.layout || p.normalization != r.normalization ||
            p.semantic != r.semantic || p.optionality != r.optionality ||
            p.quantization_bits != r.quantization_bits || p.rank != r.rank) {
            return false;
        }
        for (uint32_t d = 0; d < p.rank; ++d) {
            if (p.shape_max[d] < r.shape_min[d] || p.shape_min[d] > r.shape_max[d]) {
                return false;
            }
        }
        if ((r.flags & EF_CONTRACT_TENSOR_FLAG_REQUIRE_FINITE) != 0 &&
            (p.flags & EF_CONTRACT_TENSOR_FLAG_REQUIRE_FINITE) == 0) {
            return false;
        }
        if (r.has_bounds == 1) {
            if (p.has_bounds != 1 || p.value_max < r.value_min || p.value_min > r.value_max) {
                return false;
            }
        }
    }
    return true;
}

bool tensor_matches_manifest_input(const ef_contract_tensor_t& tensor,
                                   const uint32_t manifest_dtype, uint32_t manifest_rank,
                                   const uint32_t* manifest_dims) {
    if (static_cast<uint32_t>(tensor.dtype) != manifest_dtype || tensor.rank != manifest_rank ||
        manifest_dims == nullptr) {
        return false;
    }
    for (uint32_t d = 0; d < manifest_rank; ++d) {
        if (tensor.shape_min[d] != static_cast<int64_t>(manifest_dims[d]) ||
            tensor.shape_max[d] != static_cast<int64_t>(manifest_dims[d])) {
            return false;
        }
    }
    return true;
}

namespace {

struct OperationEntry {
    std::string id;
    uint64_t version = 0;
    ef_contract_t input_contract{};
    ef_contract_t output_contract{};
    uint32_t declared_copies = 0;
    uint32_t declared_allocations = 1;
    uint64_t max_resource_estimate_bytes = 0;
    bool allowlisted = false;
    bool builtin = false;
    OperationImpl impl;
};

std::mutex& registry_mutex() {
    static std::mutex mutex;
    return mutex;
}

std::map<std::pair<std::string, uint64_t>, OperationEntry>& operation_registry() {
    static std::map<std::pair<std::string, uint64_t>, OperationEntry> entries;
    return entries;
}

ef_contract_tensor_t make_tensor(const char* name, ef_dtype_t dtype, uint32_t layout,
                                 uint32_t optionality, uint32_t normalization, uint32_t semantic,
                                 uint32_t bits, uint32_t flags, uint32_t rank,
                                 const int64_t* min_dims, const int64_t* max_dims,
                                 uint32_t has_bounds, double value_min, double value_max) {
    ef_contract_tensor_t t{};
    t.struct_size = sizeof t;
    t.struct_version = EF_CONTRACT_TENSOR_VERSION;
    copy_token(t.port_name, sizeof t.port_name, name);
    t.dtype = dtype;
    t.layout = layout;
    t.optionality = optionality;
    t.normalization = normalization;
    t.semantic = semantic;
    t.quantization_bits = bits;
    t.flags = flags;
    t.rank = rank;
    for (uint32_t i = 0; i < rank; ++i) {
        t.shape_min[i] = min_dims[i];
        t.shape_max[i] = max_dims[i];
    }
    t.has_bounds = has_bounds;
    t.value_min = value_min;
    t.value_max = value_max;
    return t;
}

ef_contract_t make_contract(const char* id, uint64_t version, bool input_side,
                            const ef_contract_tensor_t& tensor) {
    ef_contract_t c{};
    c.struct_size = sizeof c;
    c.struct_version = EF_CONTRACT_VERSION;
    copy_token(c.contract_id, sizeof c.contract_id, id);
    c.contract_version = version;
    c.schema_version = EF_CONTRACT_SCHEMA_VERSION;
    if (input_side) {
        c.input_count = 1;
        c.inputs[0] = tensor;
    } else {
        c.output_count = 1;
        c.outputs[0] = tensor;
    }
    return c;
}

void ensure_builtins_initialized_locked() {
    auto& entries = operation_registry();
    if (entries.count({"layout_nhwc_to_nchw_normalize", 1})) return;
    const int64_t in_min[4] = {1, 1, 1, 3};
    const int64_t in_max[4] = {1, 4096, 4096, 3};
    ef_contract_tensor_t in_tensor =
        make_tensor("image", EF_DTYPE_UINT8, EF_CONTRACT_LAYOUT_NHWC,
                    EF_CONTRACT_OPTIONALITY_REQUIRED, EF_CONTRACT_NORMALIZATION_NONE,
                    EF_CONTRACT_SEMANTIC_IMAGE_RGB, 8, EF_CONTRACT_TENSOR_FLAG_REQUIRE_FINITE, 4,
                    in_min, in_max, 1, 0.0, 255.0);
    const int64_t out_min[4] = {1, 3, 1, 1};
    const int64_t out_max[4] = {1, 3, 4096, 4096};
    ef_contract_tensor_t out_tensor =
        make_tensor("image", EF_DTYPE_FLOAT32, EF_CONTRACT_LAYOUT_NCHW,
                    EF_CONTRACT_OPTIONALITY_REQUIRED,
                    EF_CONTRACT_NORMALIZATION_UNIT_RANGE_0_1, EF_CONTRACT_SEMANTIC_IMAGE_RGB, 32,
                    EF_CONTRACT_TENSOR_FLAG_REQUIRE_FINITE, 4, out_min, out_max, 1, 0.0, 1.0);
    OperationEntry entry;
    entry.id = "layout_nhwc_to_nchw_normalize";
    entry.version = 1;
    entry.input_contract = make_contract("builtin.layout_nhwc_to_nchw_normalize.input", 1, true,
                                         in_tensor);
    entry.output_contract =
        make_contract("builtin.layout_nhwc_to_nchw_normalize.output", 1, false, out_tensor);
    entry.declared_copies = 1;
    entry.declared_allocations = 1;
    entry.max_resource_estimate_bytes = 3ull * 4096ull * 4096ull * 4ull; // worst-case bounded output
    entry.allowlisted = true;
    entry.builtin = true;
    entry.impl = [](const std::vector<const ef_contract_bound_value_t*>& inputs,
                    std::vector<uint8_t>* out_bytes, OperationOutputMeta* out_meta,
                    std::string* error) -> ef_status_t {
        if (inputs.size() != 1 || inputs[0] == nullptr || inputs[0]->tensor == nullptr) {
            if (error) *error = "conversion input missing";
            return EF_INVALID_ARGUMENT;
        }
        const ef_tensor_desc_t* desc = inputs[0]->tensor;
        const int64_t n = desc->shape[0];
        const int64_t h = desc->shape[1];
        const int64_t w = desc->shape[2];
        const int64_t c = desc->shape[3];
        if (n != 1 || c != 3 || h <= 0 || w <= 0 || h > 4096 || w > 4096) {
            if (error) *error = "conversion supports NHWC [1,H,W,3] with H/W 1..4096";
            return EF_INVALID_ARGUMENT;
        }
        const uint64_t elements = static_cast<uint64_t>(3 * h * w);
        const uint64_t bytes = elements * sizeof(float);
        out_bytes->resize(static_cast<size_t>(bytes));
        const uint8_t* src = static_cast<const uint8_t*>(desc->data);
        float* dst = reinterpret_cast<float*>(out_bytes->data());
        const int64_t hw = h * w;
        for (int64_t y = 0; y < h; ++y) {
            for (int64_t x = 0; x < w; ++x) {
                for (int64_t ch = 0; ch < 3; ++ch) {
                    const uint64_t src_index =
                        static_cast<uint64_t>((y * w + x) * 3 + ch);
                    const uint64_t dst_index =
                        static_cast<uint64_t>(ch * hw + y * w + x);
                    dst[dst_index] = static_cast<float>(src[src_index]) / 255.0f;
                }
            }
        }
        std::memset(out_meta, 0, sizeof *out_meta);
        out_meta->dtype = EF_DTYPE_FLOAT32;
        out_meta->rank = 4;
        out_meta->dims[0] = 1;
        out_meta->dims[1] = 3;
        out_meta->dims[2] = h;
        out_meta->dims[3] = w;
        out_meta->layout = EF_CONTRACT_LAYOUT_NCHW;
        out_meta->byte_length = bytes;
        out_meta->copies = 1;
        out_meta->bytes_allocated = bytes;
        out_meta->estimated_bytes = bytes;
        return EF_OK;
    };
    entries[{entry.id, entry.version}] = entry;
}

ef_status_t find_operation(const std::string& id, uint64_t version, OperationEntry* out,
                           ef_contract_error_t* error, bool require_allowlisted) {
    std::lock_guard<std::mutex> lock(registry_mutex());
    ensure_builtins_initialized_locked();
    auto& entries = operation_registry();
    auto it = entries.find({id, version});
    if (it != entries.end()) {
        if (require_allowlisted && !it->second.allowlisted) {
            return fail(error, EF_NOT_SUPPORTED, EF_CONTRACT_LAYER_OPERATION,
                        EF_CONTRACT_ERR_OPERATION_UNAVAILABLE, -1, "", "operation_id",
                        "operation is registered but not allowlisted");
        }
        *out = it->second;
        return EF_OK;
    }
    for (const auto& kv : entries) {
        if (kv.first.first == id) {
            return fail(error, EF_NOT_FOUND, EF_CONTRACT_LAYER_OPERATION,
                        EF_CONTRACT_ERR_OPERATION_VERSION, -1, "", "operation_version",
                        "operation id exists but requested version is not registered");
        }
    }
    return fail(error, EF_NOT_FOUND, EF_CONTRACT_LAYER_OPERATION,
                EF_CONTRACT_ERR_OPERATION_UNKNOWN, -1, "", "operation_id",
                "operation is not registered in the allowlisted registry");
}

}  // namespace

ef_status_t register_custom_operation(const CustomOperationInput& input, std::string* error) {
    if (error) error->clear();
    if (!valid_id(input.operation_id.c_str(), EF_CONTRACT_OP_ID_MAX) ||
        input.operation_version == 0 || !input.impl) {
        if (error) *error = "custom operation id/version/implementation invalid";
        return EF_INVALID_ARGUMENT;
    }
    if (input.operation_id.rfind("test.", 0) != 0) {
        if (error) *error = "only test.* custom operations are accepted by this seam";
        return EF_NOT_SUPPORTED;
    }
    ef_contract_error_t contract_error;
    if (validate_contract(&input.input_contract, &contract_error) != EF_OK ||
        validate_contract(&input.output_contract, &contract_error) != EF_OK) {
        if (error) *error = std::string("operation contract invalid: ") + contract_error.message;
        return EF_INVALID_ARGUMENT;
    }
    if (input.input_contract.input_count == 0 || input.input_contract.output_count != 0 ||
        input.output_contract.output_count == 0 || input.output_contract.input_count != 0) {
        if (error) *error = "operation signature contracts must be one-sided";
        return EF_INVALID_ARGUMENT;
    }
    if (input.declared_copies > 8 || input.declared_allocations == 0 ||
        input.declared_allocations > 8 || input.max_resource_estimate_bytes == 0 ||
        input.max_resource_estimate_bytes > EF_OPERATION_MAX_RESOURCE_BYTES) {
        if (error) *error = "operation copy/allocation/resource declaration is out of bounds";
        return EF_INVALID_ARGUMENT;
    }
    std::lock_guard<std::mutex> lock(registry_mutex());
    ensure_builtins_initialized_locked();
    auto& entries = operation_registry();
    const auto key = std::make_pair(input.operation_id, input.operation_version);
    if (entries.count(key)) {
        if (error) *error = "operation id/version already registered";
        return EF_CONFLICT;
    }
    OperationEntry entry;
    entry.id = input.operation_id;
    entry.version = input.operation_version;
    entry.input_contract = input.input_contract;
    entry.output_contract = input.output_contract;
    entry.declared_copies = input.declared_copies;
    entry.declared_allocations = input.declared_allocations;
    entry.max_resource_estimate_bytes = input.max_resource_estimate_bytes;
    entry.allowlisted = input.allowlisted;
    entry.builtin = false;
    entry.impl = input.impl;
    entries[key] = entry;
    return EF_OK;
}

void clear_custom_operations_for_test() {
    std::lock_guard<std::mutex> lock(registry_mutex());
    auto& entries = operation_registry();
    for (auto it = entries.begin(); it != entries.end();) {
        if (!it->second.builtin && it->first.first.rfind("test.", 0) == 0) {
            it = entries.erase(it);
        } else {
            ++it;
        }
    }
}

ef_status_t list_operations(ef_operation_info_t* out_infos, uint32_t capacity,
                            uint32_t* out_count) {
    if (out_count == nullptr) return EF_INVALID_ARGUMENT;
    if (capacity > 0 && out_infos == nullptr) return EF_INVALID_ARGUMENT;
    std::lock_guard<std::mutex> lock(registry_mutex());
    ensure_builtins_initialized_locked();
    std::vector<const OperationEntry*> builtin;
    for (const auto& kv : operation_registry()) {
        if (kv.second.builtin) builtin.push_back(&kv.second);
    }
    *out_count = static_cast<uint32_t>(builtin.size());
    const uint32_t copied =
        std::min<uint32_t>(capacity, static_cast<uint32_t>(builtin.size()));
    for (uint32_t i = 0; i < copied; ++i) {
        std::memset(&out_infos[i], 0, sizeof out_infos[i]);
        out_infos[i].struct_size = sizeof out_infos[i];
        out_infos[i].struct_version = EF_OPERATION_INFO_VERSION;
        copy_token(out_infos[i].operation_id, sizeof out_infos[i].operation_id,
                   builtin[i]->id.c_str());
        out_infos[i].operation_version = builtin[i]->version;
        out_infos[i].declared_copies = builtin[i]->declared_copies;
        out_infos[i].declared_allocations = builtin[i]->declared_allocations;
        out_infos[i].flags = 1u;
    }
    return EF_OK;
}

ef_status_t describe_operation(const char* operation_id, uint64_t operation_version,
                               ef_operation_desc_t* out_desc, ef_contract_error_t* error) {
    clear_error(error);
    if (operation_id == nullptr || out_desc == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_OPERATION,
                    EF_CONTRACT_ERR_OPERATION_SIGNATURE, -1, "", "operation_id",
                    "operation describe arguments invalid");
    }
    OperationEntry entry;
    ef_status_t status = find_operation(operation_id, operation_version, &entry, error, true);
    if (status != EF_OK) return status;
    std::memset(out_desc, 0, sizeof *out_desc);
    out_desc->struct_size = sizeof *out_desc;
    out_desc->struct_version = EF_OPERATION_DESC_VERSION;
    copy_token(out_desc->operation_id, sizeof out_desc->operation_id, entry.id.c_str());
    out_desc->operation_version = entry.version;
    out_desc->input_contract = entry.input_contract;
    out_desc->output_contract = entry.output_contract;
    out_desc->declared_copies = entry.declared_copies;
    out_desc->declared_allocations = entry.declared_allocations;
    out_desc->max_resource_estimate_bytes = entry.max_resource_estimate_bytes;
    out_desc->flags = entry.allowlisted ? 1u : 0u;
    return EF_OK;
}

ef_status_t execute_operation(const char* operation_id, uint64_t operation_version,
                              const ef_contract_bound_value_t* inputs, uint32_t input_count,
                              const ef_contract_t* required_output_contract,
                              OperationOutput* out_output, ef_contract_error_t* error) {
    clear_error(error);
    if (out_output == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_OPERATION,
                    EF_CONTRACT_ERR_OPERATION_SIGNATURE, -1, "", "output",
                    "operation output pointer is null");
    }
    *out_output = OperationOutput{};
    if (operation_id == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_OPERATION,
                    EF_CONTRACT_ERR_OPERATION_SIGNATURE, -1, "", "operation_id",
                    "operation id is null");
    }
    OperationEntry entry;
    ef_status_t status = find_operation(operation_id, operation_version, &entry, error, true);
    if (status != EF_OK) return status;
    status = validate_contract(&entry.input_contract, error);
    if (status != EF_OK) return status;
    status = validate_contract(&entry.output_contract, error);
    if (status != EF_OK) return status;
    if (input_count != entry.input_contract.input_count) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_INSTANCE_VALUES,
                    EF_CONTRACT_ERR_VALUE_MISSING, -1, "", "inputs",
                    "operation input count does not match signature");
    }
    status = validate_contract_values(&entry.input_contract, inputs, input_count, false, error);
    if (status != EF_OK) return status;
    if (required_output_contract != nullptr) {
        status = validate_contract(required_output_contract, error);
        if (status != EF_OK) {
            if (error != nullptr) {
                error->layer = EF_CONTRACT_LAYER_OPERATION;
                error->code = EF_CONTRACT_ERR_OPERATION_SIGNATURE;
            }
            return status;
        }
        if (required_output_contract->output_count == 0) {
            return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_OPERATION,
                        EF_CONTRACT_ERR_OPERATION_SIGNATURE, -1, "", "required_output_contract",
                        "required output contract has no output port");
        }
    }
    std::vector<const ef_contract_bound_value_t*> input_ptrs;
    input_ptrs.reserve(input_count);
    for (uint32_t i = 0; i < input_count; ++i) input_ptrs.push_back(&inputs[i]);
    std::vector<uint8_t> raw;
    OperationOutputMeta meta;
    std::string impl_error;
    ef_status_t impl_status = entry.impl(input_ptrs, &raw, &meta, &impl_error);
    if (impl_status != EF_OK) {
        return fail(error, impl_status, EF_CONTRACT_LAYER_OPERATION,
                    EF_CONTRACT_ERR_OPERATION_FAILED, -1, "", "operation",
                    impl_error.empty() ? "operation implementation failed" : impl_error.c_str());
    }
    if (meta.copies != entry.declared_copies ||
        meta.bytes_allocated > entry.max_resource_estimate_bytes ||
        meta.bytes_allocated != raw.size()) {
        return fail(error, EF_QUOTA, EF_CONTRACT_LAYER_OPERATION,
                    EF_CONTRACT_ERR_OPERATION_RESOURCE, -1, "", "resource",
                    "operation copy/allocation/resource exceeded declared contract");
    }
    if (meta.rank == 0 || meta.rank > EF_MAX_TENSOR_RANK || raw.size() != meta.byte_length) {
        return fail(error, EF_INVALID_ARGUMENT, EF_CONTRACT_LAYER_OPERATION,
                    EF_CONTRACT_ERR_OPERATION_OUTPUT_MISMATCH, -1, "", "output",
                    "operation produced an inconsistent output descriptor");
    }
    /* Build a borrowed tensor descriptor for output validation before exposing. */
    ef_tensor_desc_t out_desc{};
    out_desc.struct_size = sizeof out_desc;
    out_desc.struct_version = EF_TENSOR_DESC_VERSION;
    out_desc.dtype = meta.dtype;
    out_desc.rank = meta.rank;
    for (uint32_t i = 0; i < meta.rank; ++i) out_desc.shape[i] = meta.dims[i];
    out_desc.data = raw.empty() ? nullptr : raw.data();
    out_desc.data_size = raw.size();
    ef_contract_bound_value_t out_binding{};
    out_binding.struct_size = sizeof out_binding;
    out_binding.struct_version = EF_CONTRACT_BOUND_VALUE_VERSION;
    copy_token(out_binding.port_name, sizeof out_binding.port_name,
               entry.output_contract.outputs[0].port_name);
    out_binding.present = 1;
    out_binding.layout = meta.layout;
    out_binding.tensor = &out_desc;
    status = validate_contract_values(&entry.output_contract, &out_binding, 1, true, error);
    if (status != EF_OK) {
        if (error != nullptr) {
            error->layer = EF_CONTRACT_LAYER_OPERATION;
            error->code = EF_CONTRACT_ERR_OPERATION_OUTPUT_MISMATCH;
            copy_token(error->message, sizeof error->message,
                       "operation output does not satisfy its output contract");
        }
        return status;
    }
    if (required_output_contract != nullptr) {
        ef_contract_bound_value_t required_binding = out_binding;
        copy_token(required_binding.port_name, sizeof required_binding.port_name,
                   required_output_contract->outputs[0].port_name);
        status = validate_contract_values(required_output_contract, &required_binding, 1, true,
                                          error);
        if (status != EF_OK) {
            if (error != nullptr) {
                error->layer = EF_CONTRACT_LAYER_OPERATION;
                error->code = EF_CONTRACT_ERR_OPERATION_OUTPUT_MISMATCH;
                copy_token(error->message, sizeof error->message,
                           "operation output does not satisfy required downstream contract");
            }
            return status;
        }
    }
    out_output->buffer = Buffer::copy_from(raw.data(), raw.size());
    out_output->meta = meta;
    if (out_output->buffer == nullptr) {
        return fail(error, EF_OUT_OF_MEMORY, EF_CONTRACT_LAYER_OPERATION,
                    EF_CONTRACT_ERR_OPERATION_RESOURCE, -1, "", "buffer",
                    "operation output allocation failed");
    }
    return EF_OK;
}

}  // namespace edgeflow::contract
