#include "runtime/runtime_capabilities.h"

#include "model/sha256.h"

#include <cstring>
#include <set>
#include <sstream>

namespace edgeflow::runtime {

namespace {

ef_status_t fail(std::string* error, ef_status_t status, const char* message) {
    if (error != nullptr) *error = message;
    return status;
}

bool valid_text(const char* value, std::size_t max_len, bool allow_unknown) {
    if (value == nullptr) return false;
    const std::size_t length = std::strlen(value);
    if (length == 0 || length > max_len) return false;
    if (allow_unknown && std::strcmp(value, "unknown") == 0) return true;
    for (std::size_t i = 0; i < length; ++i) {
        const unsigned char c = static_cast<unsigned char>(value[i]);
        if (c < 0x20 || c >= 0x7f) return false;
    }
    return true;
}

}  // namespace

std::string canonical_core_text(const ef_runtime_capabilities_t& caps) {
    std::ostringstream out;
    out << "edgeflow.runtime.capabilities.v1\n";
    out << "runtime_id=" << caps.runtime_id << "\n";
    out << "runtime_version=" << caps.runtime_version << "\n";
    out << "build_id=" << caps.build_id << "\n";
    out << "report_version=" << caps.report_version << "\n";
    out << "runtime_abi_version=" << caps.runtime_abi_version << "\n";
    out << "runtime_semver=" << caps.runtime_major << '.' << caps.runtime_minor << '.'
        << caps.runtime_patch << "\n";
    out << "source=" << caps.source << "\n";
    out << "confidence=" << caps.confidence << "\n";
    out << "formats=";
    for (std::uint32_t i = 0; i < caps.supported_format_count; ++i) {
        if (i != 0) out << ',';
        out << caps.supported_formats[i];
    }
    out << "\nprecisions=";
    for (std::uint32_t i = 0; i < caps.supported_precision_count; ++i) {
        if (i != 0) out << ',';
        out << caps.supported_precisions[i];
    }
    out << "\ndtypes=";
    for (std::uint32_t i = 0; i < caps.supported_dtype_count; ++i) {
        if (i != 0) out << ',';
        out << static_cast<int>(caps.supported_dtypes[i]);
    }
    out << "\noperator_inventory_known=" << (caps.operator_inventory_known ? 1 : 0) << "\n";
    out << "ops=";
    if (caps.supported_op_count == 0) {
        out << '-';
    } else {
        for (std::uint32_t i = 0; i < caps.supported_op_count; ++i) {
            if (i != 0) out << ',';
            out << caps.supported_ops[i];
        }
    }
    out << "\ncapability_state=";
    for (std::uint32_t i = 0; i < EF_MODEL_CAPABILITY_COUNT; ++i) {
        if (i != 0) out << ',';
        out << static_cast<int>(caps.capability_state[i]);
    }
    out << "\nconfigured_backend=" << caps.configured_backend << "\n";
    out << "observed_backend=" << caps.observed_backend << "\n";
    return out.str();
}

std::string serialize_capabilities(const ef_runtime_capabilities_t& caps) {
    std::string text = canonical_core_text(caps);
    text += "snapshot_key=";
    text += caps.snapshot_key;
    text += "\n";
    return text;
}

ef_status_t validate_capabilities(
    const ef_runtime_capabilities_t& caps,
    bool require_snapshot_key,
    std::string* error) {
    if (caps.struct_size < sizeof(ef_runtime_capabilities_t)) {
        return fail(error, EF_INVALID_ARGUMENT, "capability struct_size is too small");
    }
    if (caps.struct_version != EF_RUNTIME_CAPABILITIES_VERSION) {
        return fail(error, EF_NOT_SUPPORTED, "unsupported capability struct_version");
    }
    if (caps.flags != 0) {
        return fail(error, EF_INVALID_ARGUMENT, "unknown critical capability flag set");
    }
    auto valid_ident = [](const char* value, std::size_t max_len, bool allow_unknown) {
        if (!valid_text(value, max_len, allow_unknown)) return false;
        for (const char* p = value; *p != '\0'; ++p) {
            const char c = *p;
            const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                            (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-' ||
                            c == '+';
            if (!ok) return false;
        }
        return true;
    };
    if (!valid_ident(caps.runtime_id, EF_RUNTIME_ID_MAX, true)) {
        return fail(error, EF_INVALID_ARGUMENT, "runtime_id is invalid");
    }
    if (!valid_ident(caps.runtime_version, EF_RUNTIME_VERSION_MAX, false)) {
        return fail(error, EF_INVALID_ARGUMENT, "runtime_version is invalid");
    }
    if (!valid_ident(caps.build_id, EF_RUNTIME_BUILD_MAX, false)) {
        return fail(error, EF_INVALID_ARGUMENT, "build_id is invalid");
    }
    if (!valid_ident(caps.report_version, EF_RUNTIME_REPORT_MAX, false)) {
        return fail(error, EF_INVALID_ARGUMENT, "report_version is invalid");
    }
    if (caps.runtime_abi_version < 1) {
        return fail(error, EF_INVALID_ARGUMENT, "runtime_abi_version must be >= 1");
    }
    if (!valid_text(caps.source, EF_RUNTIME_SOURCE_MAX, false)) {
        return fail(error, EF_INVALID_ARGUMENT, "capability source is invalid");
    }
    if (caps.confidence > 100) {
        return fail(error, EF_INVALID_ARGUMENT, "confidence is outside 0..100");
    }
    if (caps.supported_format_count == 0 ||
        caps.supported_format_count > EF_RUNTIME_MAX_FORMATS) {
        return fail(error, EF_INVALID_ARGUMENT, "supported_formats count is out of range");
    }
    std::set<std::string> formats;
    for (std::uint32_t i = 0; i < caps.supported_format_count; ++i) {
        if (!valid_ident(caps.supported_formats[i], EF_RUNTIME_FORMAT_MAX, false) ||
            !formats.insert(caps.supported_formats[i]).second) {
            return fail(error, EF_INVALID_ARGUMENT, "supported format entry is invalid or duplicate");
        }
    }
    if (caps.supported_precision_count > EF_RUNTIME_MAX_PRECISIONS) {
        return fail(error, EF_INVALID_ARGUMENT, "supported_precisions count is out of range");
    }
    std::set<std::string> precisions;
    for (std::uint32_t i = 0; i < caps.supported_precision_count; ++i) {
        if (!valid_ident(caps.supported_precisions[i], EF_RUNTIME_PRECISION_MAX + 16, false) ||
            !precisions.insert(caps.supported_precisions[i]).second) {
            return fail(error, EF_INVALID_ARGUMENT, "supported precision entry is invalid");
        }
    }
    if (caps.supported_dtype_count > EF_RUNTIME_MAX_DTYPES) {
        return fail(error, EF_INVALID_ARGUMENT, "supported_dtypes count is out of range");
    }
    std::set<int> dtypes;
    for (std::uint32_t i = 0; i < caps.supported_dtype_count; ++i) {
        const int dtype = static_cast<int>(caps.supported_dtypes[i]);
        if (dtype < EF_DTYPE_FLOAT32 || dtype > EF_DTYPE_BOOL ||
            !dtypes.insert(dtype).second) {
            return fail(error, EF_INVALID_ARGUMENT, "supported dtype entry is invalid");
        }
    }
    if (caps.operator_inventory_known != 0 && caps.operator_inventory_known != 1) {
        return fail(error, EF_INVALID_ARGUMENT, "operator_inventory_known must be 0 or 1");
    }
    if (caps.supported_op_count > EF_RUNTIME_MAX_OPS) {
        return fail(error, EF_INVALID_ARGUMENT, "supported_ops count is out of range");
    }
    if (caps.operator_inventory_known == 0 && caps.supported_op_count != 0) {
        return fail(error, EF_INVALID_ARGUMENT,
                    "unknown operator inventory must not list supported operators");
    }
    std::set<std::string> ops;
    for (std::uint32_t i = 0; i < caps.supported_op_count; ++i) {
        if (!valid_text(caps.supported_ops[i], EF_RUNTIME_OP_MAX, false) ||
            !ops.insert(caps.supported_ops[i]).second) {
            return fail(error, EF_INVALID_ARGUMENT, "supported op entry is invalid");
        }
    }
    for (std::uint32_t i = 0; i < EF_MODEL_CAPABILITY_COUNT; ++i) {
        if (caps.capability_state[i] > EF_CAPABILITY_SUPPORTED) {
            return fail(error, EF_INVALID_ARGUMENT, "capability tri-state value is invalid");
        }
    }
    if (!valid_ident(caps.configured_backend, EF_RUNTIME_BACKEND_MAX, true) ||
        !valid_ident(caps.observed_backend, EF_RUNTIME_BACKEND_MAX, true)) {
        return fail(error, EF_INVALID_ARGUMENT, "backend label is invalid");
    }
    if (require_snapshot_key) {
        const std::string core = canonical_core_text(caps);
        edgeflow::model::Sha256 hasher;
        hasher.update(core.data(), core.size());
        if (!edgeflow::model::is_sha256_hex(caps.snapshot_key) ||
            std::string(caps.snapshot_key) != hasher.hex_digest()) {
            return fail(error, EF_INVALID_ARGUMENT,
                        "capability snapshot_key does not match canonical facts");
        }
    }
    return EF_OK;
}

ef_status_t finalize_capabilities(
    ef_runtime_capabilities_t* capabilities,
    std::string* error) {
    if (capabilities == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, "capability pointer is null");
    }
    ef_status_t status = validate_capabilities(*capabilities, false, error);
    if (status != EF_OK) return status;
    const std::string core = canonical_core_text(*capabilities);
    edgeflow::model::Sha256 hasher;
    hasher.update(core.data(), core.size());
    const std::string key = hasher.hex_digest();
    std::memcpy(capabilities->snapshot_key, key.c_str(), EF_MODEL_DIGEST_HEX + 1);
    return EF_OK;
}

bool capabilities_stale(
    const ef_runtime_capabilities_t& snapshot,
    const ef_runtime_capabilities_t& current) {
    if (std::strcmp(snapshot.snapshot_key, current.snapshot_key) != 0) return true;
    if (std::strcmp(snapshot.runtime_id, current.runtime_id) != 0) return true;
    if (std::strcmp(snapshot.runtime_version, current.runtime_version) != 0) return true;
    if (std::strcmp(snapshot.build_id, current.build_id) != 0) return true;
    if (std::strcmp(snapshot.report_version, current.report_version) != 0) return true;
    return false;
}

}  // namespace edgeflow::runtime
