#include "adapter/executorch/executorch_capabilities.h"

#include "tensor/dtype.h"

#include <cstring>
#include <string>

namespace edgeflow::adapter::executorch {
namespace {

void copy_field(char* destination, std::size_t capacity, const std::string& value) {
    if (capacity == 0) return;
    const std::size_t length = value.size() < capacity - 1 ? value.size() : capacity - 1;
    std::memcpy(destination, value.data(), length);
    destination[length] = '\0';
}

const char* precision_for_dtype(ef_dtype_t dtype) {
    switch (dtype) {
        case EF_DTYPE_FLOAT32: return "fp32";
        case EF_DTYPE_FLOAT16: return "fp16";
        default: return nullptr;
    }
}

}  // namespace

ef_runtime_capabilities_t executorch_runtime_capability_snapshot() {
    ef_runtime_capabilities_t snapshot;
    std::memset(&snapshot, 0, sizeof snapshot);
    snapshot.struct_size = sizeof snapshot;
    snapshot.struct_version = EF_RUNTIME_CAPABILITIES_VERSION;

    const compat::RuntimeCapabilities report = executorch_runtime_capabilities();
    copy_field(snapshot.runtime_id, sizeof snapshot.runtime_id, report.runtime_id);
    copy_field(snapshot.runtime_version, sizeof snapshot.runtime_version, report.runtime_version);
    copy_field(snapshot.build_id, sizeof snapshot.build_id, report.report_version);
    copy_field(snapshot.report_version, sizeof snapshot.report_version, report.report_version);
    snapshot.runtime_abi_version = 1;

    compat::RuntimeVersion version;
    if (compat::parse_runtime_version(report.runtime_version, version)) {
        snapshot.runtime_major = version.major;
        snapshot.runtime_minor = version.minor;
        snapshot.runtime_patch = version.patch;
    }
    copy_field(snapshot.source, sizeof snapshot.source,
               "EdgeFlow ExecuTorch adapter capability report (ADR-0007/ADR-0020)");
    snapshot.confidence = 80;

    snapshot.supported_format_count = 0;
    for (const auto& entry : report.formats) {
        if (entry.second.state != compat::EvidenceState::Supported) continue;
        if (snapshot.supported_format_count >= EF_RUNTIME_MAX_FORMATS) break;
        copy_field(snapshot.supported_formats[snapshot.supported_format_count],
                   sizeof snapshot.supported_formats[0], entry.first);
        ++snapshot.supported_format_count;
    }

    snapshot.supported_precision_count = 0;
    snapshot.supported_dtype_count = 0;
    for (const auto& entry : report.dtypes) {
        if (entry.second.state != compat::EvidenceState::Supported) continue;
        if (snapshot.supported_dtype_count < EF_RUNTIME_MAX_DTYPES) {
            snapshot.supported_dtypes[snapshot.supported_dtype_count++] = entry.first;
        }
        const char* precision = precision_for_dtype(entry.first);
        if (precision != nullptr && snapshot.supported_precision_count < EF_RUNTIME_MAX_PRECISIONS) {
            copy_field(snapshot.supported_precisions[snapshot.supported_precision_count],
                       sizeof snapshot.supported_precisions[0], precision);
            ++snapshot.supported_precision_count;
        }
    }

    // M0/M3 keep operator inventory unknown (no approved extraction exists);
    // every operator lookup stays UNKNOWN/probe-needed, never unsupported.
    snapshot.operator_inventory_known = 0;
    snapshot.supported_op_count = 0;

    // Tri-state capability facts: only facts with direct adapter evidence are
    // SUPPORTED; everything not provable remains UNKNOWN.
    for (std::uint32_t i = 0; i < EF_MODEL_CAPABILITY_COUNT; ++i) {
        snapshot.capability_state[i] = EF_CAPABILITY_UNKNOWN;
    }
    const compat::Evidence cpu = compat::lookup_device_feature(report, "cpu");
    if (cpu.state == compat::EvidenceState::Supported) {
        snapshot.capability_state[0] = EF_CAPABILITY_SUPPORTED;  // EF_MODEL_CAP_CPU
    }
    const compat::Evidence fp16 = compat::lookup_dtype(report, EF_DTYPE_FLOAT16);
    if (fp16.state == compat::EvidenceState::Supported) {
        snapshot.capability_state[7] = EF_CAPABILITY_SUPPORTED;  // EF_MODEL_CAP_FP16
    }

    // Configured build backend is not proof of placement; observed backend is
    // unknown until runtime instrumentation proves it.
    copy_field(snapshot.configured_backend, sizeof snapshot.configured_backend, "cpu");
    copy_field(snapshot.observed_backend, sizeof snapshot.observed_backend, "unknown");
    snapshot.flags = 0;
    return snapshot;
}

}  // namespace edgeflow::adapter::executorch
