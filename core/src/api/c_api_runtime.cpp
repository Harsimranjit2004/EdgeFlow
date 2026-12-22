#include <edgeflow/edgeflow.h>

#include "adapter/runtime_adapter_bridge.h"
#include "adapter/runtime_provider.h"
#include "api/handle_registry.h"
#include "api/model_handles.h"
#include "error/error.h"
#include "error/exception_boundary.h"
#include "model/model_registry.h"
#include "model/sha256.h"
#include "predictor/predictor.h"
#include "runtime/runtime_capabilities.h"

#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {

using edgeflow::adapter::AdapterIdentity;
using edgeflow::adapter::PinnedModelArtifact;
using edgeflow::adapter::RuntimeAdapter;
using edgeflow::model::ManifestData;
using edgeflow::model::ModelRegistry;
using edgeflow::model::Record;
using edgeflow::model::TensorContractData;

ef_status_t return_status(ef_status_t status, const std::string& error) {
    if (status != EF_OK) {
        edgeflow::error::set(status, error.empty() ? nullptr : error.c_str());
    }
    return status;
}

void copy_cstr(char* destination, std::size_t capacity, const std::string& source) {
    if (capacity == 0) return;
    const std::size_t length = source.size() < capacity - 1 ? source.size() : capacity - 1;
    std::memcpy(destination, source.data(), length);
    destination[length] = '\0';
}

bool valid_capability_output(const ef_runtime_capabilities_t* caps) {
    return caps != nullptr && caps->struct_size >= sizeof(ef_runtime_capabilities_t) &&
           caps->struct_version == EF_RUNTIME_CAPABILITIES_VERSION;
}

bool valid_resolution_output(const ef_runtime_resolution_t* resolution) {
    return resolution != nullptr &&
           resolution->struct_size >= sizeof(ef_runtime_resolution_t) &&
           resolution->struct_version == EF_RUNTIME_RESOLUTION_VERSION;
}

void append_detail(char* detail, std::size_t capacity, const std::string& text) {
    if (capacity == 0) return;
    const std::size_t current = std::strlen(detail);
    if (current >= capacity - 1) return;
    const std::size_t room = capacity - 1 - current;
    const std::size_t length = text.size() < room ? text.size() : room;
    std::memcpy(detail + current, text.data(), length);
    detail[current + length] = '\0';
}

std::string m3_reason_names(std::uint32_t reasons) {
    std::string out;
    auto add = [&out, reasons](std::uint32_t bit, const char* name) {
        if ((reasons & bit) == 0) return;
        if (!out.empty()) out += ",";
        out += name;
    };
    add(EF_RUNTIME_REASON_NOT_INSTALLED, "NOT_INSTALLED");
    add(EF_RUNTIME_REASON_TRUST_UNVERIFIED, "TRUST_UNVERIFIED");
    add(EF_RUNTIME_REASON_TRUST_MISMATCH, "TRUST_MISMATCH");
    add(EF_RUNTIME_REASON_RUNTIME_UNAVAILABLE, "RUNTIME_UNAVAILABLE");
    add(EF_RUNTIME_REASON_STALE_SNAPSHOT, "STALE_SNAPSHOT");
    add(EF_RUNTIME_REASON_OPERATOR_UNKNOWN, "OPERATOR_UNKNOWN");
    add(EF_RUNTIME_REASON_OPERATOR_LISTED_UNSUPPORTED, "OPERATOR_LISTED_UNSUPPORTED");
    add(EF_RUNTIME_REASON_ARTIFACT_MISSING, "ARTIFACT_MISSING");
    add(EF_RUNTIME_REASON_DIGEST_CHANGED, "DIGEST_CHANGED");
    return out;
}

bool contract_matches(const edgeflow::TensorSpec& spec, const TensorContractData& contract) {
    if (spec.dtype != contract.dtype || spec.rank != contract.rank) return false;
    if (spec.rank > EF_MAX_TENSOR_RANK) return false;
    for (std::uint32_t i = 0; i < contract.rank; ++i) {
        if (contract.dimensions[i] == 0 ||
            spec.shape[i] != static_cast<std::int64_t>(contract.dimensions[i])) {
            return false;
        }
    }
    return true;
}

struct SnapshotHolder {
    ef_capability_snapshot_t snapshot{};
    std::vector<const char*> format_ptrs;
    std::vector<const char*> precision_ptrs;
    std::vector<const char*> op_ptrs;
};

void build_model_snapshot(
    const ef_runtime_capabilities_t& runtime,
    const ManifestData& manifest,
    SnapshotHolder* holder) {
    std::memset(&holder->snapshot, 0, sizeof(holder->snapshot));
    ef_capability_snapshot_t& snapshot = holder->snapshot;
    snapshot.struct_size = sizeof(snapshot);
    snapshot.struct_version = EF_MODEL_CAPABILITY_SNAPSHOT_VERSION;
    snapshot.runtime_id = runtime.runtime_id;
    snapshot.runtime_abi_version = runtime.runtime_abi_version;
    snapshot.runtime_major = runtime.runtime_major;
    snapshot.runtime_minor = runtime.runtime_minor;
    snapshot.runtime_patch = runtime.runtime_patch;
    snapshot.source = runtime.source;
    snapshot.confidence = runtime.confidence;
    holder->format_ptrs.clear();
    for (std::uint32_t i = 0; i < runtime.supported_format_count; ++i) {
        holder->format_ptrs.push_back(runtime.supported_formats[i]);
    }
    for (std::uint32_t i = 0; i < holder->format_ptrs.size(); ++i) {
        snapshot.supported_formats[i] = holder->format_ptrs[i];
    }
    snapshot.supported_format_count = static_cast<std::uint32_t>(holder->format_ptrs.size());
    holder->precision_ptrs.clear();
    for (std::uint32_t i = 0; i < runtime.supported_precision_count; ++i) {
        holder->precision_ptrs.push_back(runtime.supported_precisions[i]);
    }
    for (std::uint32_t i = 0; i < holder->precision_ptrs.size(); ++i) {
        snapshot.supported_precisions[i] = holder->precision_ptrs[i];
    }
    snapshot.supported_precision_count = static_cast<std::uint32_t>(holder->precision_ptrs.size());
    holder->op_ptrs.clear();
    if (runtime.operator_inventory_known != 0) {
        for (std::uint32_t i = 0; i < runtime.supported_op_count; ++i) {
            holder->op_ptrs.push_back(runtime.supported_ops[i]);
        }
    } else {
        // Unknown inventory: do not let the M1 predicate mislabel required
        // operators as unsupported; the resolver adds PROBE_NEEDED/OPERATOR_UNKNOWN.
        for (const std::string& op : manifest.required_ops) {
            holder->op_ptrs.push_back(op.c_str());
        }
    }
    std::uint32_t op_count = 0;
    for (std::uint32_t i = 0; i < holder->op_ptrs.size() && i < EF_MODEL_MAX_SNAPSHOT_OPS; ++i) {
        snapshot.supported_ops[i] = holder->op_ptrs[i];
        ++op_count;
    }
    snapshot.supported_op_count = op_count;
    std::memcpy(snapshot.capability_state, runtime.capability_state,
                sizeof(snapshot.capability_state));
    snapshot.flags = 0;
}

ef_status_t validate_trust_verdict_struct(const ef_trust_verdict_report_t* verdict) {
    if (verdict == nullptr) return EF_INVALID_ARGUMENT;
    if (verdict->struct_size < sizeof(ef_trust_verdict_report_t)) return EF_INVALID_ARGUMENT;
    if (verdict->struct_version != EF_TRUST_VERDICT_VERSION) return EF_INVALID_ARGUMENT;
    return EF_OK;
}

}  // namespace

extern "C" EF_API ef_status_t ef_runtime_probe_capabilities(
    ef_runtime_capabilities_t* out_capabilities) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (!valid_capability_output(out_capabilities)) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT,
                                        "capability output is null or has invalid structure version");
        }
        ef_runtime_capabilities_t caps;
        std::memset(&caps, 0, sizeof caps);
        caps.struct_size = sizeof caps;
        caps.struct_version = EF_RUNTIME_CAPABILITIES_VERSION;
        if (!edgeflow::adapter::probe_registered_runtime_capabilities(&caps)) {
            return edgeflow::error::set(
                EF_NOT_SUPPORTED,
                "no runtime adapter provider is registered for capability probing");
        }
        std::string error;
        const ef_status_t status = edgeflow::runtime::finalize_capabilities(&caps, &error);
        if (status != EF_OK) return return_status(status, error);
        *out_capabilities = caps;
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_runtime_capabilities_finalize(
    ef_runtime_capabilities_t* capabilities) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (!valid_capability_output(capabilities)) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT,
                                        "capability pointer is null or has invalid structure version");
        }
        std::string error;
        const ef_status_t status =
            edgeflow::runtime::finalize_capabilities(capabilities, &error);
        return return_status(status, error);
    });
}

extern "C" EF_API ef_status_t ef_runtime_capabilities_serialize(
    const ef_runtime_capabilities_t* capabilities,
    char* out_text,
    size_t out_capacity,
    size_t* out_size) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (!valid_capability_output(capabilities) || out_text == nullptr || out_size == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "serialize argument is null or invalid");
        }
        std::string error;
        const ef_status_t status =
            edgeflow::runtime::validate_capabilities(*capabilities, true, &error);
        if (status != EF_OK) return return_status(status, error);
        const std::string text = edgeflow::runtime::serialize_capabilities(*capabilities);
        *out_size = text.size();
        if (out_capacity < text.size()) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "serialization buffer is too small");
        }
        std::memcpy(out_text, text.data(), text.size());
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_runtime_capabilities_is_stale(
    const ef_runtime_capabilities_t* snapshot,
    const ef_runtime_capabilities_t* current,
    uint32_t* out_stale) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (!valid_capability_output(snapshot) || !valid_capability_output(current) ||
            out_stale == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "staleness argument is null or invalid");
        }
        std::string error;
        ef_status_t status =
            edgeflow::runtime::validate_capabilities(*snapshot, true, &error);
        if (status != EF_OK) return return_status(status, error);
        status = edgeflow::runtime::validate_capabilities(*current, true, &error);
        if (status != EF_OK) return return_status(status, error);
        *out_stale = edgeflow::runtime::capabilities_stale(*snapshot, *current) ? 1u : 0u;
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_runtime_resolve_model(
    ef_model_registry_t* registry,
    const char* model_id,
    int64_t version,
    const char* variant,
    const char* expected_manifest_digest,
    const ef_runtime_capabilities_t* runtime_capabilities,
    const ef_trust_verdict_report_t* trust_verdict,
    ef_runtime_resolution_t* out_resolution) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        auto registry_handle = edgeflow::api::acquire_model_registry(registry);
        if (!registry_handle) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "invalid model registry handle");
        }
        if (model_id == nullptr || model_id[0] == '\0' || variant == nullptr ||
            variant[0] == '\0' || version < 1) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "model identity or version is invalid");
        }
        if (!valid_resolution_output(out_resolution)) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT,
                                        "resolution output is null or has invalid structure version");
        }
        if (expected_manifest_digest != nullptr &&
            !edgeflow::model::is_sha256_hex(expected_manifest_digest)) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "expected manifest digest is malformed");
        }
        const ef_status_t trust_valid = validate_trust_verdict_struct(trust_verdict);
        if (trust_valid != EF_OK) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT,
                                        "a valid M2 trust verdict is required for resolution");
        }

        ef_runtime_capabilities_t local_caps;
        const ef_runtime_capabilities_t* caps = runtime_capabilities;
        bool probe_available = false;
        ef_runtime_capabilities_t current_caps;
        std::string error;
        if (caps == nullptr) {
            std::memset(&current_caps, 0, sizeof current_caps);
            current_caps.struct_size = sizeof current_caps;
            current_caps.struct_version = EF_RUNTIME_CAPABILITIES_VERSION;
            if (!edgeflow::adapter::probe_registered_runtime_capabilities(&current_caps)) {
                return edgeflow::error::set(
                    EF_NOT_SUPPORTED, "no runtime adapter provider is registered for resolution");
            }
            const ef_status_t finalized =
                edgeflow::runtime::finalize_capabilities(&current_caps, &error);
            if (finalized != EF_OK) return return_status(finalized, error);
            probe_available = true;
            local_caps = current_caps;
            caps = &local_caps;
        } else {
            if (!valid_capability_output(caps)) {
                return edgeflow::error::set(EF_INVALID_ARGUMENT,
                                            "runtime capability pointer is null or invalid");
            }
            const ef_status_t valid =
                edgeflow::runtime::validate_capabilities(*caps, true, &error);
            if (valid != EF_OK) return return_status(valid, error);
            std::memset(&current_caps, 0, sizeof current_caps);
            current_caps.struct_size = sizeof current_caps;
            current_caps.struct_version = EF_RUNTIME_CAPABILITIES_VERSION;
            if (edgeflow::adapter::probe_registered_runtime_capabilities(&current_caps)) {
                const ef_status_t finalized =
                    edgeflow::runtime::finalize_capabilities(&current_caps, &error);
                if (finalized == EF_OK) probe_available = true;
            }
        }

        Record record;
        ef_status_t status = registry_handle->lookup(model_id, version, variant, &record, &error);
        if (status != EF_OK) return return_status(status, error);

        std::memset(out_resolution, 0, sizeof(*out_resolution));
        out_resolution->struct_size = sizeof(*out_resolution);
        out_resolution->struct_version = EF_RUNTIME_RESOLUTION_VERSION;
        copy_cstr(out_resolution->model_id, sizeof out_resolution->model_id, record.manifest.model_id);
        out_resolution->version = record.manifest.version;
        copy_cstr(out_resolution->variant, sizeof out_resolution->variant, record.manifest.variant);
        copy_cstr(out_resolution->manifest_digest, sizeof out_resolution->manifest_digest,
                  record.manifest.digest);
        copy_cstr(out_resolution->runtime_id, sizeof out_resolution->runtime_id, caps->runtime_id);
        copy_cstr(out_resolution->runtime_version, sizeof out_resolution->runtime_version,
                  caps->runtime_version);
        copy_cstr(out_resolution->build_id, sizeof out_resolution->build_id, caps->build_id);
        copy_cstr(out_resolution->snapshot_key, sizeof out_resolution->snapshot_key,
                  caps->snapshot_key);
        out_resolution->state = record.state;
        if (record.manifest_loaded && !record.manifest.artifacts.empty()) {
            copy_cstr(out_resolution->artifact_sha256, sizeof out_resolution->artifact_sha256,
                      record.manifest.artifacts[0].sha256);
            std::uint64_t total = 0;
            for (const auto& artifact : record.manifest.artifacts) total += artifact.size_bytes;
            out_resolution->artifact_bytes = total;
        }

        std::uint32_t reasons = 0;
        bool hard = false;
        bool probe = false;
        std::string detail;

        if (record.state != EF_MODEL_STATE_INSTALLED) {
            reasons |= EF_RUNTIME_REASON_NOT_INSTALLED;
            hard = true;
        }
        if (!record.manifest_loaded) {
            reasons |= EF_MODEL_REASON_METADATA_CORRUPT;
            hard = true;
        }
        if (trust_verdict->verdict != EF_TRUST_VERDICT_TRUSTED) {
            reasons |= EF_RUNTIME_REASON_TRUST_UNVERIFIED;
            hard = true;
        } else if (std::strcmp(trust_verdict->manifest_digest, record.manifest.digest.c_str()) != 0) {
            reasons |= EF_RUNTIME_REASON_TRUST_MISMATCH;
            hard = true;
        }
        if (expected_manifest_digest != nullptr &&
            std::strcmp(expected_manifest_digest, record.manifest.digest.c_str()) != 0) {
            reasons |= EF_RUNTIME_REASON_DIGEST_CHANGED;
            hard = true;
        }
        std::string artifact_path_value;
        if (record.manifest_loaded) {
            const ef_status_t artifact_status = registry_handle->artifact_path(
                model_id, version, variant, &artifact_path_value, nullptr, nullptr, &error);
            if (artifact_status != EF_OK) {
                reasons |= EF_RUNTIME_REASON_ARTIFACT_MISSING;
                hard = true;
            }
        }

        bool unknown_operators = false;
        if (record.manifest_loaded) {
            SnapshotHolder snapshot_holder;
            build_model_snapshot(*caps, record.manifest, &snapshot_holder);
            ef_model_compatibility_result_t compat;
            std::memset(&compat, 0, sizeof compat);
            compat.struct_size = sizeof compat;
            compat.struct_version = EF_MODEL_COMPAT_RESULT_VERSION;
            status = registry_handle->check_manifest_compatible(
                record.manifest, &snapshot_holder.snapshot, &compat, &error);
            if (status != EF_OK) return return_status(status, error);
            reasons |= compat.reasons;
            if (compat.verdict == EF_MODEL_VERDICT_INCOMPATIBLE) hard = true;
            if (compat.verdict == EF_MODEL_VERDICT_PROBE_NEEDED) probe = true;
            if (caps->operator_inventory_known == 0 && !record.manifest.required_ops.empty()) {
                reasons &= ~static_cast<std::uint32_t>(EF_MODEL_REASON_OPERATOR_UNSUPPORTED);
                reasons |= EF_RUNTIME_REASON_OPERATOR_UNKNOWN;
                probe = true;
                unknown_operators = true;
            } else if ((compat.reasons & EF_MODEL_REASON_OPERATOR_UNSUPPORTED) != 0) {
                reasons |= EF_RUNTIME_REASON_OPERATOR_LISTED_UNSUPPORTED;
            }
            if (compat.detail[0] != '\0') detail = compat.detail;
        }
        if (probe_available &&
            edgeflow::runtime::capabilities_stale(*caps, current_caps)) {
            reasons |= EF_RUNTIME_REASON_STALE_SNAPSHOT;
            probe = true;
        }

        if (hard) {
            out_resolution->verdict = EF_MODEL_VERDICT_INCOMPATIBLE;
        } else if (probe) {
            out_resolution->verdict = EF_MODEL_VERDICT_PROBE_NEEDED;
        } else {
            out_resolution->verdict = EF_MODEL_VERDICT_COMPATIBLE;
            reasons = 0;
        }
        out_resolution->reasons = reasons;

        if (out_resolution->verdict == EF_MODEL_VERDICT_COMPATIBLE) {
            detail = "compatible";
        } else {
            if (detail.empty()) {
                detail = out_resolution->verdict == EF_MODEL_VERDICT_PROBE_NEEDED
                             ? "probe needed"
                             : "incompatible";
            }
            const std::string m3_names = m3_reason_names(reasons & 0xffff0000u);
            if (!m3_names.empty()) {
                detail += " [";
                detail += m3_names;
                detail += "]";
            }
        }
        copy_cstr(out_resolution->detail, sizeof out_resolution->detail, detail);
        (void)unknown_operators;
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_runtime_predictor_create(
    ef_engine_t* engine,
    ef_model_registry_t* registry,
    const ef_runtime_resolution_t* resolution,
    ef_predictor_t** out_predictor) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_predictor == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "predictor output is null");
        }
        *out_predictor = nullptr;
        if (engine == nullptr || registry == nullptr) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "engine or registry handle is null");
        }
        auto engine_ref = edgeflow::api::acquire_engine(engine);
        if (!engine_ref) return edgeflow::error::set(EF_INVALID_HANDLE, "invalid engine handle");
        auto registry_handle = edgeflow::api::acquire_model_registry(registry);
        if (!registry_handle) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "invalid model registry handle");
        }
        if (!valid_resolution_output(resolution)) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "resolution is null or invalid");
        }
        if (resolution->flags != 0 || resolution->verdict != EF_MODEL_VERDICT_COMPATIBLE ||
            resolution->reasons != 0) {
            return edgeflow::error::set(EF_INVALID_STATE,
                                        "pinned resolution is not eligible for execution");
        }
        if (resolution->model_id[0] == '\0' || resolution->variant[0] == '\0' ||
            resolution->version < 1 ||
            !edgeflow::model::is_sha256_hex(resolution->manifest_digest) ||
            !edgeflow::model::is_sha256_hex(resolution->artifact_sha256) ||
            resolution->artifact_bytes == 0 || resolution->runtime_id[0] == '\0' ||
            resolution->runtime_version[0] == '\0' || resolution->build_id[0] == '\0' ||
            !edgeflow::model::is_sha256_hex(resolution->snapshot_key)) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "pinned resolution is incomplete");
        }
        std::string error;
        Record record;
        ef_status_t status = registry_handle->lookup(
            resolution->model_id, resolution->version, resolution->variant, &record, &error);
        if (status == EF_NOT_FOUND) {
            return edgeflow::error::set(EF_NOT_FOUND,
                                        "pinned model record no longer exists in the registry");
        }
        if (status != EF_OK) return return_status(status, error);
        if (record.state != EF_MODEL_STATE_INSTALLED || !record.manifest_loaded ||
            record.manifest.digest != resolution->manifest_digest) {
            return edgeflow::error::set(EF_STALE,
                                        "pinned model state or manifest digest changed after resolution");
        }
        std::string artifact_path_value;
        std::string artifact_sha;
        std::uint64_t artifact_size = 0;
        status = registry_handle->artifact_path(
            resolution->model_id, resolution->version, resolution->variant,
            &artifact_path_value, &artifact_sha, &artifact_size, &error);
        if (status != EF_OK) {
            return edgeflow::error::set(EF_STALE,
                                        "pinned artifact blob is unavailable or changed");
        }
        if (artifact_sha != resolution->artifact_sha256 ||
            artifact_size != resolution->artifact_bytes) {
            return edgeflow::error::set(EF_STALE, "pinned artifact identity changed after resolution");
        }

        std::unique_ptr<RuntimeAdapter> adapter =
            edgeflow::adapter::create_registered_runtime_adapter();
        if (!adapter) {
            return edgeflow::error::set(EF_NOT_SUPPORTED,
                                        "no runtime adapter provider is registered");
        }
        auto close_adapter = [&adapter]() {
            if (adapter) {
                std::string ignored;
                adapter->close(&ignored);
            }
        };
        const AdapterIdentity identity = adapter->identity();
        if (identity.runtime_id != resolution->runtime_id ||
            identity.runtime_version != resolution->runtime_version ||
            identity.build_id != resolution->build_id) {
            close_adapter();
            return edgeflow::error::set(EF_STALE,
                                        "runtime identity changed after resolution");
        }
        ef_runtime_capabilities_t current_caps;
        std::memset(&current_caps, 0, sizeof current_caps);
        current_caps.struct_size = sizeof current_caps;
        current_caps.struct_version = EF_RUNTIME_CAPABILITIES_VERSION;
        if (edgeflow::adapter::probe_registered_runtime_capabilities(&current_caps)) {
            const ef_status_t finalized =
                edgeflow::runtime::finalize_capabilities(&current_caps, &error);
            if (finalized != EF_OK) {
                close_adapter();
                return return_status(finalized, error);
            }
            if (std::strcmp(current_caps.snapshot_key, resolution->snapshot_key) != 0) {
                close_adapter();
                return edgeflow::error::set(EF_STALE,
                                            "runtime capabilities changed after resolution");
            }
        }

        PinnedModelArtifact pinned;
        pinned.model_id = record.manifest.model_id;
        pinned.version = record.manifest.version;
        pinned.variant = record.manifest.variant;
        pinned.manifest_digest = record.manifest.digest;
        pinned.artifact_path = artifact_path_value;
        pinned.artifact_sha256 = artifact_sha;
        pinned.artifact_size = artifact_size;
        pinned.format = record.manifest.format;

        status = adapter->validate(pinned, &error);
        if (status != EF_OK) {
            close_adapter();
            return return_status(status, error);
        }
        status = adapter->load(pinned, &error);
        if (status != EF_OK) {
            close_adapter();
            return return_status(status, error);
        }
        if (!contract_matches(adapter->input_spec(), record.manifest.input) ||
            !contract_matches(adapter->output_spec(), record.manifest.output)) {
            close_adapter();
            return edgeflow::error::set(
                EF_NOT_SUPPORTED,
                "runtime tensor contract disagrees with the pinned manifest contract");
        }
        auto execution =
            std::make_shared<edgeflow::RuntimeAdapterExecution>(std::move(adapter));
        auto predictor =
            std::make_shared<edgeflow::Predictor>(std::move(engine_ref), std::move(execution));
        ef_predictor_t* handle = edgeflow::api::register_predictor(std::move(predictor));
        if (handle == nullptr) {
            return edgeflow::error::set(EF_INTERNAL_ERROR, "predictor registration failed");
        }
        *out_predictor = handle;
        return EF_OK;
    });
}
