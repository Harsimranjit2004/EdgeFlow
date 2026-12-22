// M3-A02 unit tests — provenance-bearing runtime capability validation,
// deterministic serialization, canonical snapshot key and staleness checks
// (ADR-0020).
#include "runtime/runtime_capabilities.h"

#include <cstdio>
#include <cstring>
#include <string>

#define CHECK(condition)                                                                     \
    do {                                                                                     \
        if (!(condition)) {                                                                  \
            std::fprintf(stderr, "CHECK FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            return 1;                                                                        \
        }                                                                                    \
    } while (0)

namespace {

ef_runtime_capabilities_t make_valid() {
    ef_runtime_capabilities_t caps;
    std::memset(&caps, 0, sizeof caps);
    caps.struct_size = sizeof caps;
    caps.struct_version = EF_RUNTIME_CAPABILITIES_VERSION;
    std::strcpy(caps.runtime_id, "executorch");
    std::strcpy(caps.runtime_version, "1.5.0");
    std::strcpy(caps.build_id, "1.5.0+985c1cec");
    std::strcpy(caps.report_version, "1.5.0+985c1cec");
    caps.runtime_abi_version = 1;
    caps.runtime_major = 1;
    caps.runtime_minor = 5;
    caps.runtime_patch = 0;
    std::strcpy(caps.source, "unit-test provenance");
    caps.confidence = 80;
    caps.supported_format_count = 1;
    std::strcpy(caps.supported_formats[0], "pte");
    caps.supported_precision_count = 1;
    std::strcpy(caps.supported_precisions[0], "fp32");
    caps.supported_dtype_count = 1;
    caps.supported_dtypes[0] = EF_DTYPE_FLOAT32;
    caps.operator_inventory_known = 0;
    caps.supported_op_count = 0;
    for (std::uint32_t i = 0; i < EF_MODEL_CAPABILITY_COUNT; ++i) {
        caps.capability_state[i] = EF_CAPABILITY_UNKNOWN;
    }
    caps.capability_state[0] = EF_CAPABILITY_SUPPORTED;
    std::strcpy(caps.configured_backend, "cpu");
    std::strcpy(caps.observed_backend, "unknown");
    return caps;
}

int test_validation_and_finalize() {
    ef_runtime_capabilities_t caps = make_valid();
    std::string error;

    // Unfinalized record: facts valid, key empty.
    CHECK(edgeflow::runtime::validate_capabilities(caps, false, &error) == EF_OK);
    CHECK(edgeflow::runtime::validate_capabilities(caps, true, &error) == EF_INVALID_ARGUMENT);
    CHECK(error.find("snapshot_key") != std::string::npos);

    CHECK(edgeflow::runtime::finalize_capabilities(&caps, &error) == EF_OK);
    CHECK(std::strlen(caps.snapshot_key) == 64);
    CHECK(edgeflow::runtime::validate_capabilities(caps, true, &error) == EF_OK);

    // Finalization is deterministic for identical facts.
    ef_runtime_capabilities_t again = make_valid();
    CHECK(edgeflow::runtime::finalize_capabilities(&again, &error) == EF_OK);
    CHECK(std::strcmp(caps.snapshot_key, again.snapshot_key) == 0);

    // Mutating a fact without refinalizing invalidates the key.
    ef_runtime_capabilities_t tampered = caps;
    std::strcpy(tampered.observed_backend, "cpu");
    CHECK(edgeflow::runtime::validate_capabilities(tampered, true, &error) ==
          EF_INVALID_ARGUMENT);
    CHECK(edgeflow::runtime::finalize_capabilities(&tampered, &error) == EF_OK);
    CHECK(std::strcmp(tampered.snapshot_key, caps.snapshot_key) != 0);

    // Structured rejections.
    auto base = make_valid();
    auto bad = base;
    bad.struct_size = sizeof(bad) - 1;
    CHECK(edgeflow::runtime::finalize_capabilities(&bad, &error) == EF_INVALID_ARGUMENT);
    bad = base;
    bad.struct_version = 2;
    CHECK(edgeflow::runtime::finalize_capabilities(&bad, &error) == EF_NOT_SUPPORTED);
    bad = base;
    bad.flags = 1;
    CHECK(edgeflow::runtime::finalize_capabilities(&bad, &error) == EF_INVALID_ARGUMENT);
    bad = base;
    bad.runtime_id[0] = '\0';
    CHECK(edgeflow::runtime::finalize_capabilities(&bad, &error) == EF_INVALID_ARGUMENT);
    bad = base;
    std::strcpy(bad.runtime_version, "1.5.0 bad");
    CHECK(edgeflow::runtime::finalize_capabilities(&bad, &error) == EF_INVALID_ARGUMENT);
    bad = base;
    std::strcpy(bad.source, "");
    CHECK(edgeflow::runtime::finalize_capabilities(&bad, &error) == EF_INVALID_ARGUMENT);
    bad = base;
    bad.confidence = 101;
    CHECK(edgeflow::runtime::finalize_capabilities(&bad, &error) == EF_INVALID_ARGUMENT);
    bad = base;
    bad.runtime_abi_version = 0;
    CHECK(edgeflow::runtime::finalize_capabilities(&bad, &error) == EF_INVALID_ARGUMENT);
    bad = base;
    bad.supported_format_count = 0;
    CHECK(edgeflow::runtime::finalize_capabilities(&bad, &error) == EF_INVALID_ARGUMENT);
    bad = base;
    bad.supported_format_count = 2;
    std::strcpy(bad.supported_formats[1], "pte");
    CHECK(edgeflow::runtime::finalize_capabilities(&bad, &error) == EF_INVALID_ARGUMENT);
    bad = base;
    bad.supported_dtype_count = 1;
    bad.supported_dtypes[0] = EF_DTYPE_UNKNOWN;
    CHECK(edgeflow::runtime::finalize_capabilities(&bad, &error) == EF_INVALID_ARGUMENT);
    bad = base;
    bad.operator_inventory_known = 2;
    CHECK(edgeflow::runtime::finalize_capabilities(&bad, &error) == EF_INVALID_ARGUMENT);
    bad = base;
    bad.operator_inventory_known = 0;
    bad.supported_op_count = 1;
    std::strcpy(bad.supported_ops[0], "aten::conv2d");
    CHECK(edgeflow::runtime::finalize_capabilities(&bad, &error) == EF_INVALID_ARGUMENT);
    bad = base;
    bad.capability_state[1] = 3;
    CHECK(edgeflow::runtime::finalize_capabilities(&bad, &error) == EF_INVALID_ARGUMENT);
    bad = base;
    std::strcpy(bad.configured_backend, "");
    CHECK(edgeflow::runtime::finalize_capabilities(&bad, &error) == EF_INVALID_ARGUMENT);
    bad = base;
    std::strcpy(bad.configured_backend, "cpu gpu");
    CHECK(edgeflow::runtime::finalize_capabilities(&bad, &error) == EF_INVALID_ARGUMENT);

    // Known operator inventory is accepted once explicitly listed.
    ef_runtime_capabilities_t known = make_valid();
    known.operator_inventory_known = 1;
    known.supported_op_count = 1;
    std::strcpy(known.supported_ops[0], "aten::conv2d");
    CHECK(edgeflow::runtime::finalize_capabilities(&known, &error) == EF_OK);
    return 0;
}

int test_serialization() {
    ef_runtime_capabilities_t caps = make_valid();
    std::string error;
    CHECK(edgeflow::runtime::finalize_capabilities(&caps, &error) == EF_OK);
    const std::string text = edgeflow::runtime::serialize_capabilities(caps);
    const std::string again = edgeflow::runtime::serialize_capabilities(caps);
    CHECK(text == again);
    CHECK(text.rfind("edgeflow.runtime.capabilities.v1\n", 0) == 0);
    CHECK(text.find("runtime_id=executorch\n") != std::string::npos);
    CHECK(text.find("runtime_version=1.5.0\n") != std::string::npos);
    CHECK(text.find("build_id=1.5.0+985c1cec\n") != std::string::npos);
    CHECK(text.find("source=unit-test provenance\n") != std::string::npos);
    CHECK(text.find("confidence=80\n") != std::string::npos);
    CHECK(text.find("formats=pte\n") != std::string::npos);
    CHECK(text.find("precisions=fp32\n") != std::string::npos);
    CHECK(text.find("operator_inventory_known=0\n") != std::string::npos);
    CHECK(text.find("ops=-\n") != std::string::npos);
    CHECK(text.find("configured_backend=cpu\n") != std::string::npos);
    CHECK(text.find("observed_backend=unknown\n") != std::string::npos);
    CHECK(text.find("snapshot_key=" + std::string(caps.snapshot_key)) != std::string::npos);

    // Configured and observed backend are distinct facts in serialization.
    ef_runtime_capabilities_t observed = caps;
    std::strcpy(observed.observed_backend, "cpu");
    CHECK(edgeflow::runtime::finalize_capabilities(&observed, &error) == EF_OK);
    const std::string observed_text = edgeflow::runtime::serialize_capabilities(observed);
    CHECK(observed_text.find("observed_backend=cpu\n") != std::string::npos);
    CHECK(observed_text != text);
    return 0;
}

int test_staleness() {
    ef_runtime_capabilities_t current = make_valid();
    std::string error;
    CHECK(edgeflow::runtime::finalize_capabilities(&current, &error) == EF_OK);
    CHECK(!edgeflow::runtime::capabilities_stale(current, current));

    ef_runtime_capabilities_t same = current;
    CHECK(!edgeflow::runtime::capabilities_stale(same, current));

    ef_runtime_capabilities_t old_version = current;
    std::strcpy(old_version.runtime_version, "1.4.0");
    std::strcpy(old_version.build_id, "1.4.0+11111111");
    std::strcpy(old_version.report_version, "1.4.0+11111111");
    CHECK(edgeflow::runtime::finalize_capabilities(&old_version, &error) == EF_OK);
    CHECK(edgeflow::runtime::capabilities_stale(old_version, current));
    CHECK(edgeflow::runtime::capabilities_stale(current, old_version));

    ef_runtime_capabilities_t different_runtime = current;
    std::strcpy(different_runtime.runtime_id, "other");
    CHECK(edgeflow::runtime::finalize_capabilities(&different_runtime, &error) == EF_OK);
    CHECK(edgeflow::runtime::capabilities_stale(different_runtime, current));

    ef_runtime_capabilities_t different_fact = current;
    different_fact.capability_state[1] = EF_CAPABILITY_SUPPORTED;
    CHECK(edgeflow::runtime::finalize_capabilities(&different_fact, &error) == EF_OK);
    CHECK(edgeflow::runtime::capabilities_stale(different_fact, current));
    return 0;
}

}  // namespace

int main() {
    if (test_validation_and_finalize() != 0) return 1;
    if (test_serialization() != 0) return 1;
    if (test_staleness() != 0) return 1;
    std::printf("M3 capability provenance/staleness unit OK\n");
    return 0;
}
