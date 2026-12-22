// M1 unit tests — model manifest, registry, lifecycle, leases, cache,
// transfers, reconciliation and compatibility (internal API, ADR-0018).
#include "model/model_manifest.h"
#include "model/model_registry.h"
#include "model/sha256.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <unistd.h>
#include <vector>

using edgeflow::model::ArtifactData;
using edgeflow::model::Lease;
using edgeflow::model::ManifestData;
using edgeflow::model::ModelRegistry;
using edgeflow::model::Record;
using edgeflow::model::Transfer;

namespace fs = std::filesystem;

#define CHECK(condition)                                                           \
    do {                                                                           \
        if (!(condition)) {                                                        \
            std::fprintf(stderr, "CHECK FAIL %s:%d: %s\n", __FILE__, __LINE__,     \
                         #condition);                                              \
            return 1;                                                              \
        }                                                                          \
    } while (0)

namespace {

std::string g_root;

void reset_root(const char* name) {
    g_root = (fs::temp_directory_path() / (std::string("edgeflow-m1-") + name + "-" +
                                           std::to_string(static_cast<long long>(::getpid()))))
                 .string();
    std::error_code ec;
    fs::remove_all(g_root, ec);
    fs::create_directories(g_root, ec);
}

std::string write_payload(const std::string& name, const std::string& content) {
    const std::string path = (fs::path(g_root) / name).string();
    std::ofstream stream(path, std::ios::binary);
    stream.write(content.data(), static_cast<std::streamsize>(content.size()));
    stream.close();
    return path;
}

struct ManifestFixture {
    std::string model_id = "landmarks";
    int64_t version = 1;
    std::string variant = "fp32";
    std::string precision = "fp32";
    std::string backend = "cpu";
    std::string quality = "full";
    std::string license = "Apache-2.0";
    std::string sbom = "";
    std::string format = "pte";
    std::string runtime_id = "";
    std::string required_precision = "fp32";
    std::string required_backend = "cpu";
    std::vector<std::string> ops = {"aten::conv2d"};
    uint64_t capabilities = EF_MODEL_CAP_CPU;
    uint32_t min_abi = 1;
    uint32_t rt_major = 1, rt_minor = 0, rt_patch = 0;
    std::vector<std::pair<std::string, std::string>> artifacts; // path, content
    std::vector<std::string> artifact_shas;
    std::vector<std::string> artifact_paths;
    std::vector<uint64_t> artifact_sizes;
    std::vector<const char*> op_ptrs;
    std::vector<ef_model_artifact_t> artifact_structs;

    ef_model_manifest_t build() {
        op_ptrs.clear();
        for (const std::string& op : ops) op_ptrs.push_back(op.c_str());
        artifact_structs.clear();
        artifact_shas.clear();
        artifact_paths.clear();
        artifact_sizes.clear();
        for (const auto& entry : artifacts) {
            std::string sha;
            std::uint64_t size = 0;
            const std::string path = write_payload(entry.first, entry.second);
            if (!edgeflow::model::sha256_file(path, &sha, &size)) sha.clear();
            artifact_shas.push_back(sha);
            artifact_paths.push_back(entry.first);
            artifact_sizes.push_back(size);
        }
        for (std::size_t i = 0; i < artifact_paths.size(); ++i) {
            ef_model_artifact_t artifact;
            std::memset(&artifact, 0, sizeof artifact);
            artifact.struct_size = sizeof artifact;
            artifact.struct_version = EF_MODEL_ARTIFACT_VERSION;
            artifact.path = artifact_paths[i].c_str();
            artifact.size_bytes = artifact_sizes[i];
            std::memcpy(artifact.sha256, artifact_shas[i].c_str(), EF_MODEL_DIGEST_HEX + 1);
            artifact_structs.push_back(artifact);
        }
        ef_model_manifest_t manifest;
        std::memset(&manifest, 0, sizeof manifest);
        manifest.struct_size = sizeof manifest;
        manifest.struct_version = EF_MODEL_MANIFEST_VERSION;
        manifest.schema_version = EF_MODEL_MANIFEST_SCHEMA_VERSION;
        manifest.model_id = model_id.c_str();
        manifest.version = version;
        manifest.variant = variant.c_str();
        manifest.precision = precision.c_str();
        manifest.backend = backend.c_str();
        manifest.quality = quality.c_str();
        manifest.license = license.c_str();
        manifest.sbom_ref = sbom.c_str();
        manifest.artifacts = artifact_structs.data();
        manifest.artifact_count = static_cast<uint32_t>(artifact_structs.size());
        auto fill_contract = [](ef_model_tensor_contract_t* contract, uint32_t rank,
                                const std::vector<uint32_t>& dims) {
            std::memset(contract, 0, sizeof *contract);
            contract->struct_size = sizeof *contract;
            contract->struct_version = EF_MODEL_TENSOR_CONTRACT_VERSION;
            contract->dtype = EF_DTYPE_FLOAT32;
            contract->rank = rank;
            for (std::size_t i = 0; i < dims.size(); ++i) contract->dimensions[i] = dims[i];
        };
        fill_contract(&manifest.input, 3, {1, 3, 32});
        fill_contract(&manifest.output, 2, {1, 10});
        std::memset(&manifest.constraints, 0, sizeof manifest.constraints);
        manifest.constraints.struct_size = sizeof manifest.constraints;
        manifest.constraints.struct_version = EF_MODEL_CONSTRAINTS_VERSION;
        manifest.constraints.format = format.c_str();
        manifest.constraints.min_abi_version = min_abi;
        manifest.constraints.min_runtime_major = rt_major;
        manifest.constraints.min_runtime_minor = rt_minor;
        manifest.constraints.min_runtime_patch = rt_patch;
        manifest.constraints.runtime_id = runtime_id.c_str();
        manifest.constraints.required_precision = required_precision.c_str();
        manifest.constraints.required_backend = required_backend.c_str();
        for (std::size_t i = 0; i < op_ptrs.size() && i < EF_MODEL_MAX_REQUIRED_OPS; ++i) {
            manifest.constraints.required_ops[i] = op_ptrs[i];
        }
        manifest.constraints.required_op_count = static_cast<uint32_t>(op_ptrs.size());
        manifest.constraints.required_capabilities = capabilities;
        return manifest;
    }
};

struct SnapshotFixture {
    std::string runtime_id = "executorch";
    uint32_t abi = 1;
    uint32_t major = 1, minor = 5, patch = 0;
    std::string source = "unit-test-snapshot";
    uint32_t confidence = 90;
    std::vector<std::string> formats = {"pte"};
    std::vector<std::string> precisions = {"fp32"};
    std::vector<std::string> ops = {"aten::conv2d"};
    std::array<uint8_t, EF_MODEL_CAPABILITY_COUNT> caps{};
    bool expected_io = false;
    uint32_t in_dims[3] = {1, 3, 32};
    uint32_t out_dims[2] = {1, 10};
    std::vector<const char*> format_ptrs, precision_ptrs, op_ptrs;

    ef_capability_snapshot_t build() {
        format_ptrs.clear();
        precision_ptrs.clear();
        op_ptrs.clear();
        for (auto& s : formats) format_ptrs.push_back(s.c_str());
        for (auto& s : precisions) precision_ptrs.push_back(s.c_str());
        for (auto& s : ops) op_ptrs.push_back(s.c_str());
        ef_capability_snapshot_t snap;
        std::memset(&snap, 0, sizeof snap);
        snap.struct_size = sizeof snap;
        snap.struct_version = EF_MODEL_CAPABILITY_SNAPSHOT_VERSION;
        snap.runtime_id = runtime_id.c_str();
        snap.runtime_abi_version = abi;
        snap.runtime_major = major;
        snap.runtime_minor = minor;
        snap.runtime_patch = patch;
        snap.source = source.c_str();
        snap.confidence = confidence;
        for (std::size_t i = 0; i < format_ptrs.size(); ++i) snap.supported_formats[i] = format_ptrs[i];
        snap.supported_format_count = static_cast<uint32_t>(format_ptrs.size());
        for (std::size_t i = 0; i < precision_ptrs.size(); ++i) {
            snap.supported_precisions[i] = precision_ptrs[i];
        }
        snap.supported_precision_count = static_cast<uint32_t>(precision_ptrs.size());
        for (std::size_t i = 0; i < op_ptrs.size() && i < EF_MODEL_MAX_SNAPSHOT_OPS; ++i) {
            snap.supported_ops[i] = op_ptrs[i];
        }
        snap.supported_op_count = static_cast<uint32_t>(op_ptrs.size());
        for (std::size_t i = 0; i < EF_MODEL_CAPABILITY_COUNT; ++i) {
            snap.capability_state[i] = caps[i];
        }
        snap.has_expected_io = expected_io ? 1u : 0u;
        if (expected_io) {
            auto fill = [](ef_model_tensor_contract_t* c, uint32_t rank, const uint32_t* dims) {
                std::memset(c, 0, sizeof *c);
                c->struct_size = sizeof *c;
                c->struct_version = EF_MODEL_TENSOR_CONTRACT_VERSION;
                c->dtype = EF_DTYPE_FLOAT32;
                c->rank = rank;
                for (uint32_t i = 0; i < rank; ++i) c->dimensions[i] = dims[i];
            };
            fill(&snap.expected_input, 3, in_dims);
            fill(&snap.expected_output, 2, out_dims);
        }
        return snap;
    }
};

bool valid_manifest(ManifestFixture& fixture, ManifestData* out) {
    ef_model_manifest_t manifest = fixture.build();
    std::string error;
    return edgeflow::model::manifest_from_public(&manifest, out, &error) == EF_OK;
}

ef_capability_snapshot_t default_snapshot(SnapshotFixture* fixture) {
    for (std::size_t i = 0; i < EF_MODEL_CAPABILITY_COUNT; ++i) {
        fixture->caps[i] = EF_CAPABILITY_UNSUPPORTED;
    }
    fixture->caps[0] = EF_CAPABILITY_SUPPORTED; // CPU
    return fixture->build();
}

int test_manifest_canonical_and_validation() {
    reset_root("manifest");
    ManifestFixture fixture;
    fixture.artifacts = {{"model.pte", "edgeflow-model-payload-v1"}};
    ManifestData first;
    CHECK(valid_manifest(fixture, &first));

    // Semantic equivalence: artifact order and op order do not change the
    // canonical digest.
    ManifestFixture two_a;
    two_a.ops = {"aten::conv2d", "aten::linear"};
    two_a.artifacts = {{"a.bin", "aaa"}, {"b.bin", "bbbbbb"}};
    ManifestData ma;
    CHECK(valid_manifest(two_a, &ma));
    ManifestFixture two_b;
    two_b.ops = {"aten::linear", "aten::conv2d"};
    two_b.artifacts = {{"b.bin", "bbbbbb"}, {"a.bin", "aaa"}};
    ManifestData mb;
    CHECK(valid_manifest(two_b, &mb));
    CHECK(ma.digest == mb.digest);
    CHECK(edgeflow::model::canonical_manifest_bytes(ma) ==
          edgeflow::model::canonical_manifest_bytes(mb));

    // Validation rejections.
    {
        ManifestFixture bad = fixture;
        bad.version = 0;
        bad.artifacts = {{"m.pte", "x"}};
        ef_model_manifest_t m = bad.build();
        ManifestData out;
        std::string error;
        CHECK(edgeflow::model::manifest_from_public(&m, &out, &error) == EF_INVALID_ARGUMENT);
    }
    {
        ManifestFixture bad = fixture;
        bad.model_id = "";
        bad.artifacts = {{"m.pte", "x"}};
        ef_model_manifest_t m = bad.build();
        ManifestData out;
        std::string error;
        CHECK(edgeflow::model::manifest_from_public(&m, &out, &error) == EF_INVALID_ARGUMENT);
    }
    {
        ManifestFixture bad = fixture;
        bad.artifacts = {{"a.pte", "x"}, {"a.pte", "y"}};
        ef_model_manifest_t m = bad.build();
        ManifestData out;
        std::string error;
        CHECK(edgeflow::model::manifest_from_public(&m, &out, &error) == EF_INVALID_ARGUMENT);
        CHECK(error.find("duplicate") != std::string::npos);
    }
    {
        ManifestFixture bad = fixture;
        bad.artifacts = {{"../escape.pte", "x"}};
        ef_model_manifest_t m = bad.build();
        ManifestData out;
        std::string error;
        CHECK(edgeflow::model::manifest_from_public(&m, &out, &error) == EF_INVALID_ARGUMENT);
    }
    {
        ManifestFixture bad = fixture;
        bad.artifacts = {{"m.pte", "x"}};
        ef_model_manifest_t m = bad.build();
        bad.artifact_structs[0].sha256[0] = 'Z';
        ManifestData out;
        std::string error;
        CHECK(edgeflow::model::manifest_from_public(&m, &out, &error) == EF_INVALID_ARGUMENT);
    }
    {
        ManifestFixture bad = fixture;
        bad.artifacts = {{"m.pte", "x"}};
        ef_model_manifest_t m = bad.build();
        m.schema_version = 2;
        ManifestData out;
        std::string error;
        CHECK(edgeflow::model::manifest_from_public(&m, &out, &error) == EF_NOT_SUPPORTED);
    }
    {
        ManifestFixture bad = fixture;
        bad.artifacts = {{"m.pte", "x"}};
        bad.capabilities = 1ull << 40;
        ef_model_manifest_t m = bad.build();
        ManifestData out;
        std::string error;
        CHECK(edgeflow::model::manifest_from_public(&m, &out, &error) == EF_INVALID_ARGUMENT);
    }
    {
        ManifestFixture bad = fixture;
        bad.artifacts = {{"m.pte", "x"}};
        ef_model_manifest_t m = bad.build();
        m.output.rank = 0;
        ManifestData out;
        std::string error;
        CHECK(edgeflow::model::manifest_from_public(&m, &out, &error) == EF_INVALID_ARGUMENT);
    }
    // Manifest round-trip through canonical bytes.
    const std::string bytes = edgeflow::model::canonical_manifest_bytes(first);
    ManifestData parsed;
    std::string error;
    CHECK(edgeflow::model::parse_canonical_manifest(bytes, &parsed, &error) == EF_OK);
    CHECK(parsed.digest == first.digest);
    CHECK(edgeflow::model::canonical_manifest_bytes(parsed) == bytes);
    // Unknown critical field / tampering rejected by parser.
    CHECK(edgeflow::model::parse_canonical_manifest(bytes + "unknown=1\n", &parsed, &error) ==
          EF_INVALID_ARGUMENT);
    std::string tampered = bytes;
    const std::size_t pos = tampered.find("model_id=");
    CHECK(pos != std::string::npos);
    tampered.replace(pos + 9, 2, "!!");
    CHECK(edgeflow::model::parse_canonical_manifest(tampered, &parsed, &error) == EF_INVALID_ARGUMENT);
    return 0;
}

int test_registry_register_and_discovery() {
    reset_root("registry");
    std::shared_ptr<ModelRegistry> registry;
    std::string error;
    CHECK(ModelRegistry::create(g_root, 0, &registry, &error) == EF_OK);

    ManifestFixture fixture;
    fixture.artifacts = {{"model.pte", "edgeflow-model-payload-v1"}};
    ManifestData manifest;
    CHECK(valid_manifest(fixture, &manifest));
    Record record;
    bool created = false;
    CHECK(registry->register_manifest(manifest, &record, &created, &error) == EF_OK);
    CHECK(created);
    CHECK(record.state == EF_MODEL_STATE_REGISTERED);

    // Idempotent re-registration.
    Record again;
    created = true;
    CHECK(registry->register_manifest(manifest, &again, &created, &error) == EF_OK);
    CHECK(!created);
    CHECK(again.manifest.digest == record.manifest.digest);

    // Same key, different manifest digest -> conflict.
    ManifestData conflicting = manifest;
    conflicting.precision = "fp16";
    conflicting.digest = edgeflow::model::manifest_digest_hex(conflicting);
    Record conflict_record;
    CHECK(registry->register_manifest(conflicting, &conflict_record, nullptr, &error) == EF_CONFLICT);

    // Remote catalogue candidate: metadata only, not installed.
    ManifestFixture remote_fixture;
    remote_fixture.version = 4;
    remote_fixture.artifacts = {{"model.pte", "edgeflow-model-payload-v2"}};
    ManifestData remote;
    CHECK(valid_manifest(remote_fixture, &remote));
    Record remote_record;
    CHECK(registry->catalog_discover(remote, "https://example.invalid/models/v4", &remote_record,
                                     &error) == EF_OK);
    CHECK(remote_record.state == EF_MODEL_STATE_REMOTE_ONLY);

    // Discovery listing: remote-only excluded by default, stable order.
    std::vector<Record> records;
    std::size_t total = 0;
    CHECK(registry->list(false, 0, 10, &records, &total) == EF_OK);
    CHECK(total == 1 && records.size() == 1);
    CHECK(registry->list(true, 0, 10, &records, &total) == EF_OK);
    CHECK(total == 2 && records.size() == 2);
    CHECK(records[0].manifest.version == 1 && records[1].manifest.version == 4);
    // Pagination offset.
    CHECK(registry->list(true, 1, 10, &records, &total) == EF_OK);
    CHECK(total == 2 && records.size() == 1 && records[0].manifest.version == 4);

    Record looked_up;
    CHECK(registry->lookup("landmarks", 1, "fp32", &looked_up, &error) == EF_OK);
    CHECK(looked_up.state == EF_MODEL_STATE_REGISTERED);
    CHECK(registry->lookup("landmarks", 99, "fp32", &looked_up, &error) == EF_NOT_FOUND);

    // Registration is not installed/ready: lease/activation fail.
    std::shared_ptr<Lease> lease;
    CHECK(registry->acquire_lease("landmarks", 0, "fp32", &lease, &looked_up, &error) ==
          EF_NOT_FOUND);
    uint64_t generation = 0;
    CHECK(registry->activate("landmarks", 1, "fp32", 0, &generation, &error) == EF_INVALID_STATE);

    // Variants are distinct immutable identities with distinct digests.
    ManifestFixture variant_fixture;
    variant_fixture.variant = "int8";
    variant_fixture.precision = "int8";
    variant_fixture.required_precision = "int8";
    variant_fixture.artifacts = {{"model.pte", "edgeflow-model-payload-v1"}};
    ManifestData variant;
    CHECK(valid_manifest(variant_fixture, &variant));
    CHECK(variant.digest != manifest.digest);
    Record variant_record;
    CHECK(registry->register_manifest(variant, &variant_record, nullptr, &error) == EF_OK);
    CHECK(variant_record.state == EF_MODEL_STATE_REGISTERED);
    return 0;
}

int test_import_install_and_persistence() {
    reset_root("install");
    std::shared_ptr<ModelRegistry> registry;
    std::string error;
    CHECK(ModelRegistry::create(g_root, 0, &registry, &error) == EF_OK);

    ManifestFixture fixture;
    fixture.artifacts = {{"model.pte", "edgeflow-model-payload-v1"}};
    ManifestData manifest;
    CHECK(valid_manifest(fixture, &manifest));
    const std::string source = (fs::path(g_root) / "model.pte").string();

    Record record;
    CHECK(registry->import_file(manifest, nullptr, source, &record, &error) == EF_OK);
    CHECK(record.state == EF_MODEL_STATE_INSTALLED);
    CHECK(record.manifest.digest == manifest.digest);
    CHECK(record.manifest_loaded);

    // Idempotent re-import of an installed version.
    Record again;
    CHECK(registry->import_file(manifest, nullptr, source, &again, &error) == EF_OK);
    CHECK(again.state == EF_MODEL_STATE_INSTALLED);

    // Digest mismatch: rejected and state becomes FAILED, never installed.
    ManifestFixture bad_fixture;
    bad_fixture.version = 2;
    bad_fixture.artifacts = {{"bad.pte", "edgeflow-model-payload-v1"}};
    ManifestData bad_manifest;
    CHECK(valid_manifest(bad_fixture, &bad_manifest));
    const std::string tampered = write_payload("tampered.pte", "edgeflow-model-payload-v2");
    Record failed;
    CHECK(registry->import_file(bad_manifest, nullptr, tampered, &failed, &error) == EF_INTEGRITY);
    Record looked_up;
    CHECK(registry->lookup("landmarks", 2, "fp32", &looked_up, &error) == EF_OK);
    CHECK(looked_up.state == EF_MODEL_STATE_FAILED);

    // Missing file.
    CHECK(registry->import_file(bad_manifest, nullptr,
                                (fs::path(g_root) / "missing.pte").string(), &failed, &error) ==
          EF_NOT_FOUND);

    // Multi-artifact install is explicitly unsupported in this slice.
    ManifestFixture multi_fixture;
    multi_fixture.version = 3;
    multi_fixture.artifacts = {{"a.bin", "aaaa"}, {"b.bin", "bbbb"}};
    ManifestData multi_manifest;
    CHECK(valid_manifest(multi_fixture, &multi_manifest));
    CHECK(registry->import_file(multi_manifest, nullptr, source, &failed, &error) == EF_NOT_SUPPORTED);

    // Snapshot compatibility gate before install.
    SnapshotFixture snap_fixture;
    snap_fixture.formats = {"onnx"};
    ef_capability_snapshot_t bad_snap = default_snapshot(&snap_fixture);
    ManifestFixture compat_fixture;
    compat_fixture.version = 4;
    compat_fixture.artifacts = {{"m4.pte", "edgeflow-model-payload-v1"}};
    ManifestData compat_manifest;
    CHECK(valid_manifest(compat_fixture, &compat_manifest));
    const std::string source4 = write_payload("m4.pte", "edgeflow-model-payload-v1");
    CHECK(registry->import_file(compat_manifest, &bad_snap, source4, &failed, &error) ==
          EF_NOT_SUPPORTED);
    SnapshotFixture good_snap_fixture;
    ef_capability_snapshot_t good_snap = default_snapshot(&good_snap_fixture);
    CHECK(registry->import_file(compat_manifest, &good_snap, source4, &failed, &error) == EF_OK);
    CHECK(failed.state == EF_MODEL_STATE_INSTALLED);

    // Quota enforcement: set quota below projected unique bytes.
    CHECK(registry->cache_set_quota(8, &error) == EF_OK);
    ManifestFixture quota_fixture;
    quota_fixture.version = 5;
    quota_fixture.artifacts = {{"m5.pte", "edgeflow-model-shared-payload"}};
    ManifestData quota_manifest;
    CHECK(valid_manifest(quota_fixture, &quota_manifest));
    const std::string source5 = write_payload("m5.pte", "edgeflow-model-shared-payload");
    CHECK(registry->import_file(quota_manifest, nullptr, source5, &failed, &error) == EF_QUOTA);
    CHECK(registry->cache_set_quota(0, &error) == EF_OK);
    CHECK(registry->import_file(quota_manifest, nullptr, source5, &failed, &error) == EF_OK);

    // Restart: metadata and installed records reload from disk.
    registry.reset();
    CHECK(ModelRegistry::create(g_root, 0, &registry, &error) == EF_OK);
    CHECK(registry->lookup("landmarks", 1, "fp32", &looked_up, &error) == EF_OK);
    CHECK(looked_up.state == EF_MODEL_STATE_INSTALLED);
    CHECK(registry->lookup("landmarks", 2, "fp32", &looked_up, &error) == EF_OK);
    CHECK(looked_up.state == EF_MODEL_STATE_FAILED);

    // Corrupt an installed blob and activate pointer, then restart:
    // reconciliation must quarantine, never promote or keep a dangling pointer.
    uint64_t generation = 0;
    CHECK(registry->activate("landmarks", 1, "fp32", 0, &generation, &error) == EF_OK);
    const std::string blob = (fs::path(g_root) / "blobs" / manifest.artifacts[0].sha256).string();
    {
        std::ofstream stream(blob, std::ios::binary | std::ios::trunc);
        stream << "corrupted";
    }
    registry.reset();
    CHECK(ModelRegistry::create(g_root, 0, &registry, &error) == EF_OK);
    CHECK(registry->lookup("landmarks", 1, "fp32", &looked_up, &error) == EF_OK);
    CHECK(looked_up.state == EF_MODEL_STATE_QUARANTINED);
    ef_model_reconcile_report_t report;
    std::memset(&report, 0, sizeof report);
    report.struct_size = sizeof report;
    report.struct_version = EF_MODEL_RECONCILE_REPORT_VERSION;
    CHECK(registry->reconcile(&report, &error) == EF_OK);
    CHECK(report.quarantined_total >= 1);

    // Corrupt registry metadata: preserved in quarantine/, registry starts empty.
    {
        std::ofstream stream((fs::path(g_root) / "registry.meta").string(),
                             std::ios::binary | std::ios::trunc);
        stream << "this is not registry metadata\n";
    }
    registry.reset();
    CHECK(ModelRegistry::create(g_root, 0, &registry, &error) == EF_OK);
    CHECK(registry->lookup("landmarks", 1, "fp32", &looked_up, &error) == EF_NOT_FOUND);
    CHECK(registry->reconcile(&report, &error) == EF_OK);
    CHECK(report.corrupt_metadata == 1);
    bool quarantined_file = false;
    for (const auto& entry : fs::directory_iterator(fs::path(g_root) / "quarantine")) {
        if (entry.path().filename().string().find("registry.meta.corrupt") != std::string::npos) {
            quarantined_file = true;
        }
    }
    CHECK(quarantined_file);
    return 0;
}

int test_versioning_leases_rollback_removal() {
    reset_root("lifecycle");
    std::shared_ptr<ModelRegistry> registry;
    std::string error;
    CHECK(ModelRegistry::create(g_root, 0, &registry, &error) == EF_OK);

    auto add_version = [&](int64_t version, const std::string& payload,
                           ManifestData* out_manifest) -> bool {
        ManifestFixture fixture;
        fixture.version = version;
        fixture.artifacts = {{"model.pte", payload}};
        if (!valid_manifest(fixture, out_manifest)) return false;
        const std::string source = write_payload("v" + std::to_string(version) + ".pte", payload);
        Record record;
        std::string local_error;
        return registry->import_file(*out_manifest, nullptr, source, &record, &local_error) == EF_OK;
    };
    ManifestData v1, v2;
    CHECK(add_version(1, "edgeflow-model-payload-v1", &v1));
    CHECK(add_version(2, "edgeflow-model-payload-v2", &v2));

    uint64_t gen = 0;
    CHECK(registry->activate("landmarks", 1, "fp32", 0, &gen, &error) == EF_OK);
    CHECK(gen == 1);
    CHECK(registry->activate("landmarks", 1, "fp32", 0, &gen, &error) == EF_OK);
    CHECK(gen == 1); // idempotent, no extra generation
    CHECK(registry->activate("landmarks", 1, "fp32", 99, &gen, &error) == EF_STALE);
    CHECK(registry->activate("landmarks", 9, "fp32", 0, &gen, &error) == EF_NOT_FOUND);

    // Lease resolves active version at acquisition and pins exactly that version.
    std::shared_ptr<Lease> pinned;
    Record leased;
    CHECK(registry->acquire_lease("landmarks", 0, "fp32", &pinned, &leased, &error) == EF_OK);
    CHECK(leased.manifest.version == 1);

    CHECK(registry->activate("landmarks", 2, "fp32", 1, &gen, &error) == EF_OK);
    CHECK(gen == 2);
    std::shared_ptr<Lease> second;
    CHECK(registry->acquire_lease("landmarks", 0, "fp32", &second, &leased, &error) == EF_OK);
    CHECK(leased.manifest.version == 2);

    // Old pinned version cannot be removed.
    CHECK(registry->remove("landmarks", 1, "fp32", 0, &error) == EF_PINNED);
    second.reset(); // release lease on v2
    // Active version cannot be removed without deactivation flag.
    CHECK(registry->remove("landmarks", 2, "fp32", 0, &error) == EF_INVALID_STATE);
    pinned.reset(); // release old lease -> version 1 now removable
    CHECK(registry->remove("landmarks", 1, "fp32", 0, &error) == EF_OK);
    Record looked_up;
    CHECK(registry->lookup("landmarks", 1, "fp32", &looked_up, &error) == EF_NOT_FOUND);
    // Shared blob is deleted only when no record references it.
    CHECK(!fs::exists(fs::path(g_root) / "blobs" / v1.artifacts[0].sha256));
    CHECK(fs::exists(fs::path(g_root) / "blobs" / v2.artifacts[0].sha256));

    // Operational rollback flips the pointer to a specific installed target.
    ManifestData v3;
    CHECK(add_version(3, "edgeflow-model-shared-payload", &v3));
    CHECK(registry->activate("landmarks", 3, "fp32", 0, &gen, &error) == EF_OK);
    CHECK(gen == 3);
    CHECK(registry->rollback("landmarks", 2, "fp32", 0, &gen, &error) == EF_OK);
    CHECK(gen == 4);
    CHECK(registry->rollback("landmarks", 2, "fp32", 0, &gen, &error) == EF_OK);
    CHECK(gen == 4); // already active
    CHECK(registry->rollback("landmarks", 1, "fp32", 0, &gen, &error) == EF_NOT_FOUND);
    // Corrupt rollback target fails integrity and quarantines it.
    const std::string blob3 = (fs::path(g_root) / "blobs" / v3.artifacts[0].sha256).string();
    {
        std::ofstream stream(blob3, std::ios::binary | std::ios::trunc);
        stream << "bad";
    }
    CHECK(registry->rollback("landmarks", 3, "fp32", 0, &gen, &error) == EF_INTEGRITY);
    CHECK(registry->lookup("landmarks", 3, "fp32", &looked_up, &error) == EF_OK);
    CHECK(looked_up.state == EF_MODEL_STATE_QUARANTINED);

    // Active version removal requires explicit deactivation.
    CHECK(registry->remove("landmarks", 2, "fp32", 0, &error) == EF_INVALID_STATE);
    CHECK(registry->remove("landmarks", 2, "fp32", EF_MODEL_REMOVE_ALLOW_DEACTIVATE, &error) == EF_OK);
    // No active pointer remains.
    std::shared_ptr<Lease> none;
    CHECK(registry->acquire_lease("landmarks", 0, "fp32", &none, &leased, &error) == EF_NOT_FOUND);
    return 0;
}

int test_cache_dedupe_eviction_and_reconcile() {
    reset_root("cache");
    std::shared_ptr<ModelRegistry> registry;
    std::string error;
    CHECK(ModelRegistry::create(g_root, 0, &registry, &error) == EF_OK);

    auto install = [&](const std::string& model, int64_t version, const std::string& payload,
                       ManifestData* out) -> ef_status_t {
        ManifestFixture fixture;
        fixture.model_id = model;
        fixture.version = version;
        fixture.artifacts = {{"model.pte", payload}};
        std::string local_error;
        if (!valid_manifest(fixture, out)) return EF_INVALID_ARGUMENT;
        const std::string source = write_payload(model + "-" + std::to_string(version) + ".pte",
                                                 payload);
        Record record;
        return registry->import_file(*out, nullptr, source, &record, &local_error);
    };
    ManifestData a1, b1;
    CHECK(install("alpha", 1, "edgeflow-model-shared-payload", &a1) == EF_OK);
    CHECK(install("beta", 1, "edgeflow-model-shared-payload", &b1) == EF_OK);

    ef_model_cache_stats_t stats;
    std::memset(&stats, 0, sizeof stats);
    stats.struct_size = sizeof stats;
    stats.struct_version = EF_MODEL_CACHE_STATS_VERSION;
    CHECK(registry->cache_stats(&stats, &error) == EF_OK);
    CHECK(stats.installed_records == 2);
    CHECK(stats.unique_bytes == a1.artifacts[0].size_bytes); // deduplicated bytes
    const uint64_t shared_size = a1.artifacts[0].size_bytes;

    // Removing one reference keeps the shared blob.
    CHECK(registry->remove("beta", 1, "fp32", 0, &error) == EF_OK);
    const std::string shared_blob =
        (fs::path(g_root) / "blobs" / a1.artifacts[0].sha256).string();
    CHECK(fs::exists(shared_blob));
    CHECK(registry->remove("alpha", 1, "fp32", 0, &error) == EF_OK);
    CHECK(!fs::exists(shared_blob));

    // Dedicated root for eviction ordering.
    reset_root("evict");
    registry.reset();
    CHECK(ModelRegistry::create(g_root, 0, &registry, &error) == EF_OK);
    ManifestData e1, e2, e3;
    CHECK(install("m", 1, "edgeflow-model-payload-v1", &e1) == EF_OK);
    CHECK(install("m", 2, "edgeflow-model-payload-v2", &e2) == EF_OK);
    CHECK(install("m", 3, "edgeflow-model-shared-payload", &e3) == EF_OK);
    uint64_t gen = 0;
    CHECK(registry->activate("m", 1, "fp32", 0, &gen, &error) == EF_OK);
    std::shared_ptr<Lease> lease;
    Record leased;
    CHECK(registry->acquire_lease("m", 2, "fp32", &lease, &leased, &error) == EF_OK);

    Record looked_up;
    CHECK(registry->lookup("m", 1, "fp32", &looked_up, &error) == EF_OK);
    const uint64_t s1 = e1.artifacts[0].size_bytes;
    const uint64_t s2 = e2.artifacts[0].size_bytes;
    const uint64_t s3 = e3.artifacts[0].size_bytes;
    const uint64_t total = s1 + s2 + s3;
    uint64_t freed = 0;
    // Target requires freeing at least v3; v1 active and v2 pinned are protected.
    CHECK(registry->cache_evict(total - s3, &freed, &error) == EF_OK);
    CHECK(freed == s3);
    CHECK(registry->lookup("m", 3, "fp32", &looked_up, &error) == EF_NOT_FOUND);
    CHECK(registry->lookup("m", 1, "fp32", &looked_up, &error) == EF_OK);
    CHECK(registry->lookup("m", 2, "fp32", &looked_up, &error) == EF_OK);
    // Cannot go below pinned + active bytes: nothing evicted, EF_QUOTA.
    CHECK(registry->cache_evict(0, &freed, &error) == EF_QUOTA);
    CHECK(freed == 0);
    CHECK(registry->lookup("m", 1, "fp32", &looked_up, &error) == EF_OK);
    CHECK(registry->lookup("m", 2, "fp32", &looked_up, &error) == EF_OK);
    lease.reset();

    // Reconcile: orphan staging, orphan blob, transient transfer state.
    reset_root("reconcile");
    registry.reset();
    CHECK(ModelRegistry::create(g_root, 0, &registry, &error) == EF_OK);
    ManifestFixture transfer_fixture;
    transfer_fixture.version = 7;
    transfer_fixture.artifacts = {{"t.pte", "edgeflow-model-payload-v1"}};
    ManifestData transfer_manifest;
    CHECK(valid_manifest(transfer_fixture, &transfer_manifest));
    std::shared_ptr<Transfer> transfer;
    Record transfer_record;
    CHECK(registry->begin_transfer(transfer_manifest, &transfer, &transfer_record, &error) == EF_OK);
    CHECK(transfer_record.state == EF_MODEL_STATE_DOWNLOADING);
    transfer.reset(); // provider vanished mid-transfer: record stays DOWNLOADING
    {
        std::ofstream stream((fs::path(g_root) / "staging" / "orphan.part").string());
        stream << "partial";
        stream.close();
        stream.open((fs::path(g_root) / "blobs" / "deadbeef").string());
        stream << "orphan-blob";
    }
    registry.reset();
    CHECK(ModelRegistry::create(g_root, 0, &registry, &error) == EF_OK);
    Record recovered;
    CHECK(registry->lookup("landmarks", 7, "fp32", &recovered, &error) == EF_OK);
    CHECK(recovered.state == EF_MODEL_STATE_FAILED);
    ef_model_reconcile_report_t report;
    std::memset(&report, 0, sizeof report);
    report.struct_size = sizeof report;
    report.struct_version = EF_MODEL_RECONCILE_REPORT_VERSION;
    CHECK(registry->reconcile(&report, &error) == EF_OK);
    CHECK(report.orphan_blobs_found >= 1);
    CHECK(!fs::exists(fs::path(g_root) / "staging" / "orphan.part"));
    CHECK(fs::exists(fs::path(g_root) / "blobs" / "deadbeef")); // preserved, reported only

    // Offline resolution: installed record resolves after restart without network.
    ManifestFixture offline_fixture;
    offline_fixture.model_id = "offline";
    offline_fixture.version = 1;
    offline_fixture.artifacts = {{"o.pte", "edgeflow-model-shared-payload"}};
    ManifestData offline_manifest;
    CHECK(valid_manifest(offline_fixture, &offline_manifest));
    const std::string offline_source = write_payload("o.pte", "edgeflow-model-shared-payload");
    Record installed;
    CHECK(registry->import_file(offline_manifest, nullptr, offline_source, &installed, &error) ==
          EF_OK);
    registry.reset();
    CHECK(ModelRegistry::create(g_root, 0, &registry, &error) == EF_OK);
    std::shared_ptr<Lease> offline_lease;
    Record offline_record;
    CHECK(registry->acquire_lease("offline", 1, "fp32", &offline_lease, &offline_record, &error) ==
          EF_OK);
    CHECK(offline_record.state == EF_MODEL_STATE_INSTALLED);
    offline_lease.reset();
    return 0;
}

int test_transfers_and_compatibility() {
    reset_root("compat");
    std::shared_ptr<ModelRegistry> registry;
    std::string error;
    CHECK(ModelRegistry::create(g_root, 0, &registry, &error) == EF_OK);

    ManifestFixture fixture;
    fixture.version = 1;
    fixture.artifacts = {{"model.pte", "edgeflow-model-payload-v1"}};
    ManifestData manifest;
    CHECK(valid_manifest(fixture, &manifest));
    std::shared_ptr<Transfer> transfer;
    Record record;
    CHECK(registry->begin_transfer(manifest, &transfer, &record, &error) == EF_OK);
    CHECK(record.state == EF_MODEL_STATE_DOWNLOADING);
    // Duplicate concurrent transfer dedupe.
    std::shared_ptr<Transfer> duplicate;
    CHECK(registry->begin_transfer(manifest, &duplicate, &record, &error) == EF_CONFLICT);
    CHECK(!duplicate);

    CHECK(registry->transfer_progress(*transfer, 5, manifest.artifacts[0].size_bytes, &error) ==
          EF_OK);
    CHECK(registry->transfer_progress(*transfer, 999, manifest.artifacts[0].size_bytes, &error) ==
          EF_INVALID_ARGUMENT);
    CHECK(registry->transfer_progress(*transfer, 5, 1, &error) == EF_INVALID_ARGUMENT);
    ef_model_transfer_status_t transfer_status;
    std::memset(&transfer_status, 0, sizeof transfer_status);
    transfer_status.struct_size = sizeof transfer_status;
    transfer_status.struct_version = EF_MODEL_TRANSFER_STATUS_VERSION;
    // C API fills transfer status; internal Transfer tracks normalized progress.
    CHECK(transfer->bytes_received == 5);
    const std::string staged = write_payload("staged.pte", "edgeflow-model-payload-v1");
    CHECK(registry->transfer_complete(*transfer, staged, &record, &error) == EF_OK);
    CHECK(record.state == EF_MODEL_STATE_INSTALLED);
    CHECK(transfer->finished);
    // Late duplicate completion callback must not commit twice.
    Record late;
    CHECK(registry->transfer_complete(*transfer, staged, &late, &error) == EF_INVALID_STATE);
    // Already installed: a new transfer is invalid state.
    std::shared_ptr<Transfer> again;
    CHECK(registry->begin_transfer(manifest, &again, &record, &error) == EF_INVALID_STATE);

    // Transfer cancel and fail paths.
    ManifestFixture v2_fixture;
    v2_fixture.version = 2;
    v2_fixture.artifacts = {{"m2.pte", "edgeflow-model-payload-v2"}};
    ManifestData m2;
    CHECK(valid_manifest(v2_fixture, &m2));
    std::shared_ptr<Transfer> t2;
    CHECK(registry->begin_transfer(m2, &t2, &record, &error) == EF_OK);
    CHECK(registry->transfer_cancel(*t2, &error) == EF_OK);
    Record looked_up;
    CHECK(registry->lookup("landmarks", 2, "fp32", &looked_up, &error) == EF_OK);
    CHECK(looked_up.state == EF_MODEL_STATE_REGISTERED);
    std::shared_ptr<Transfer> t3;
    CHECK(registry->begin_transfer(m2, &t3, &record, &error) == EF_OK);
    CHECK(registry->transfer_fail(*t3, &error) == EF_OK);
    CHECK(registry->lookup("landmarks", 2, "fp32", &looked_up, &error) == EF_OK);
    CHECK(looked_up.state == EF_MODEL_STATE_FAILED);

    // Compatibility: tri-state unknown capability is probe-needed, not supported.
    SnapshotFixture snap_fixture;
    snap_fixture.caps[0] = EF_CAPABILITY_SUPPORTED; // CPU supported
    snap_fixture.caps[1] = EF_CAPABILITY_UNKNOWN;   // GPU unknown
    ef_capability_snapshot_t snap = snap_fixture.build();
    Record installed_record;
    CHECK(registry->lookup("landmarks", 1, "fp32", &installed_record, &error) == EF_OK);

    ManifestFixture unknown_cap_fixture;
    unknown_cap_fixture.model_id = "capmodel";
    unknown_cap_fixture.version = 1;
    unknown_cap_fixture.variant = "gpu-fp32";
    unknown_cap_fixture.capabilities = EF_MODEL_CAP_CPU | EF_MODEL_CAP_GPU;
    unknown_cap_fixture.artifacts = {{"g.pte", "edgeflow-model-payload-v1"}};
    ManifestData unknown_cap;
    CHECK(valid_manifest(unknown_cap_fixture, &unknown_cap));
    Record cap_record;
    CHECK(registry->register_manifest(unknown_cap, &cap_record, nullptr, &error) == EF_OK);
    ef_model_compatibility_result_t result;
    std::memset(&result, 0, sizeof result);
    result.struct_size = sizeof result;
    result.struct_version = EF_MODEL_COMPAT_RESULT_VERSION;
    CHECK(registry->check_compatible("capmodel", 1, "gpu-fp32", &snap, &result, &error) == EF_OK);
    CHECK(result.verdict == EF_MODEL_VERDICT_PROBE_NEEDED);
    CHECK((result.reasons & EF_MODEL_REASON_CAPABILITY_UNKNOWN) != 0);
    CHECK(std::string(result.source) == "unit-test-snapshot");
    CHECK(result.confidence == 90);

    SnapshotFixture unsupported_fixture = snap_fixture;
    unsupported_fixture.caps[1] = EF_CAPABILITY_UNSUPPORTED;
    ef_capability_snapshot_t unsupported = unsupported_fixture.build();
    CHECK(registry->check_compatible("capmodel", 1, "gpu-fp32", &unsupported, &result, &error) ==
          EF_OK);
    CHECK(result.verdict == EF_MODEL_VERDICT_INCOMPATIBLE);
    CHECK((result.reasons & EF_MODEL_REASON_CAPABILITY_UNSUPPORTED) != 0);

    // Operator / runtime / precision / ABI / version / I/O rejections.
    ManifestFixture op_fixture;
    op_fixture.model_id = "opmodel";
    op_fixture.ops = {"aten::conv2d", "aten::unsupported_op"};
    op_fixture.required_backend = "";
    op_fixture.artifacts = {{"o.pte", "edgeflow-model-payload-v1"}};
    ManifestData op_manifest;
    CHECK(valid_manifest(op_fixture, &op_manifest));
    CHECK(registry->register_manifest(op_manifest, &cap_record, nullptr, &error) == EF_OK);
    ef_capability_snapshot_t cpu_snap = unsupported_fixture.build();
    cpu_snap.capability_state[1] = EF_CAPABILITY_UNSUPPORTED;
    CHECK(registry->check_compatible("opmodel", 1, "fp32", &cpu_snap, &result, &error) == EF_OK);
    CHECK(result.verdict == EF_MODEL_VERDICT_INCOMPATIBLE);
    CHECK((result.reasons & EF_MODEL_REASON_OPERATOR_UNSUPPORTED) != 0);

    SnapshotFixture wrong_format_fixture;
    wrong_format_fixture.formats = {"onnx"};
    wrong_format_fixture.caps[0] = EF_CAPABILITY_SUPPORTED;
    ef_capability_snapshot_t wrong_format = wrong_format_fixture.build();
    CHECK(registry->check_compatible("opmodel", 1, "fp32", &wrong_format, &result, &error) == EF_OK);
    CHECK((result.reasons & EF_MODEL_REASON_FORMAT_UNSUPPORTED) != 0);

    SnapshotFixture runtime_fixture;
    runtime_fixture.runtime_id = "other-runtime";
    runtime_fixture.caps[0] = EF_CAPABILITY_SUPPORTED;
    manifest.runtime_id = "executorch";
    ManifestFixture runtime_manifest_fixture;
    runtime_manifest_fixture.model_id = "runtimemodel";
    runtime_manifest_fixture.runtime_id = "executorch";
    runtime_manifest_fixture.artifacts = {{"r.pte", "edgeflow-model-payload-v1"}};
    ManifestData runtime_manifest;
    CHECK(valid_manifest(runtime_manifest_fixture, &runtime_manifest));
    CHECK(registry->register_manifest(runtime_manifest, &cap_record, nullptr, &error) == EF_OK);
    ef_capability_snapshot_t runtime_snap = runtime_fixture.build();
    CHECK(registry->check_compatible("runtimemodel", 1, "fp32", &runtime_snap, &result, &error) ==
          EF_OK);
    CHECK((result.reasons & EF_MODEL_REASON_RUNTIME_MISMATCH) != 0);

    SnapshotFixture abi_fixture;
    abi_fixture.abi = 1;
    abi_fixture.major = 0;
    abi_fixture.minor = 9;
    abi_fixture.caps[0] = EF_CAPABILITY_SUPPORTED;
    ef_capability_snapshot_t abi_snap = abi_fixture.build();
    ManifestFixture abi_manifest_fixture;
    abi_manifest_fixture.model_id = "abimodel";
    abi_manifest_fixture.rt_major = 1;
    abi_manifest_fixture.rt_minor = 5;
    abi_manifest_fixture.artifacts = {{"a.pte", "edgeflow-model-payload-v1"}};
    ManifestData abi_manifest;
    CHECK(valid_manifest(abi_manifest_fixture, &abi_manifest));
    CHECK(registry->register_manifest(abi_manifest, &cap_record, nullptr, &error) == EF_OK);
    CHECK(registry->check_compatible("abimodel", 1, "fp32", &abi_snap, &result, &error) == EF_OK);
    CHECK((result.reasons & EF_MODEL_REASON_VERSION_TOO_OLD) != 0);

    SnapshotFixture io_fixture;
    io_fixture.caps[0] = EF_CAPABILITY_SUPPORTED;
    io_fixture.expected_io = true;
    io_fixture.in_dims[2] = 64; // manifest expects [1,3,32]
    ef_capability_snapshot_t io_snap = io_fixture.build();
    CHECK(registry->check_compatible("abimodel", 1, "fp32", &io_snap, &result, &error) == EF_OK);
    CHECK((result.reasons & EF_MODEL_REASON_IO_MISMATCH) != 0);

    // Variant discovery returns distinct candidates, never swaps variants.
    ManifestFixture fp16_fixture;
    fp16_fixture.model_id = "variantmodel";
    fp16_fixture.variant = "fp32";
    fp16_fixture.precision = "fp32";
    fp16_fixture.required_precision = "fp32";
    fp16_fixture.artifacts = {{"f.pte", "edgeflow-model-payload-v1"}};
    ManifestData v_fp32;
    CHECK(valid_manifest(fp16_fixture, &v_fp32));
    ManifestFixture int8_fixture = fp16_fixture;
    int8_fixture.variant = "int8";
    int8_fixture.precision = "int8";
    int8_fixture.required_precision = "int8";
    ManifestData v_int8;
    CHECK(valid_manifest(int8_fixture, &v_int8));
    CHECK(registry->register_manifest(v_fp32, &cap_record, nullptr, &error) == EF_OK);
    CHECK(registry->register_manifest(v_int8, &cap_record, nullptr, &error) == EF_OK);
    SnapshotFixture v_snap_fixture;
    v_snap_fixture.caps[0] = EF_CAPABILITY_SUPPORTED;
    v_snap_fixture.precisions = {"fp32"};
    ef_capability_snapshot_t v_snap = v_snap_fixture.build();
    std::vector<ef_model_compatibility_result_t> results;
    std::size_t total = 0;
    CHECK(registry->discover_compatible(&v_snap, 100, &results, &total, &error) == EF_OK);
    CHECK(results.size() == total);
    std::size_t fp32_index = total, int8_index = total;
    for (std::size_t i = 0; i < results.size(); ++i) {
        if (std::string(results[i].model_id) == "variantmodel" &&
            std::string(results[i].variant) == "fp32") {
            fp32_index = i;
        }
        if (std::string(results[i].model_id) == "variantmodel" &&
            std::string(results[i].variant) == "int8") {
            int8_index = i;
        }
    }
    CHECK(fp32_index < total && int8_index < total);
    CHECK(results[fp32_index].verdict == EF_MODEL_VERDICT_COMPATIBLE);
    CHECK(results[int8_index].verdict == EF_MODEL_VERDICT_INCOMPATIBLE);
    CHECK((results[int8_index].reasons & EF_MODEL_REASON_PRECISION_UNSUPPORTED) != 0);
    // Discovery with limited capacity still reports the full total.
    std::vector<ef_model_compatibility_result_t> partial;
    CHECK(registry->discover_compatible(&v_snap, 1, &partial, &total, &error) == EF_OK);
    CHECK(partial.size() == 1 && total > 1);
    (void)installed_record;
    return 0;
}

}  // namespace

int main() {
    int failures = 0;
    failures += test_manifest_canonical_and_validation();
    failures += test_registry_register_and_discovery();
    failures += test_import_install_and_persistence();
    failures += test_versioning_leases_rollback_removal();
    failures += test_cache_dedupe_eviction_and_reconcile();
    failures += test_transfers_and_compatibility();
    if (failures != 0) {
        std::fprintf(stderr, "MODEL LIFECYCLE UNIT: %d test group(s) failed\n", failures);
        return 1;
    }
    std::printf("MODEL LIFECYCLE UNIT OK: manifest, registry, install, lifecycle, cache, transfers, compatibility\n");
    return 0;
}
