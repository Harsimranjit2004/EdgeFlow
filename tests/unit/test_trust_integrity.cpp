// M2 unit tests — Ed25519 known answers, signed metadata/trust roots,
// freshness/replay/rollback policy, streaming integrity, hardened TAR bundle
// extraction (ADR-0019).
#include "model/model_manifest.h"
#include "model/sha256.h"
#include "trust/archive.h"
#include "trust/ed25519.h"
#include "trust/integrity.h"
#include "trust/trust_store.h"
#include "trust/trust_verify.h"

#include "fixtures/m2_trust_fixtures.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <unistd.h>
#include <vector>

using edgeflow::model::ManifestData;
using edgeflow::trust::ArchiveLimits;
using edgeflow::trust::ExpectedFile;
using edgeflow::trust::TrustStore;

namespace fs = std::filesystem;

#define CHECK(condition)                                                               \
    do {                                                                               \
        if (!(condition)) {                                                            \
            std::fprintf(stderr, "CHECK FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            return 1;                                                                  \
        }                                                                              \
    } while (0)

namespace {

std::string g_root;

void reset_root(const char* name) {
    g_root = (fs::temp_directory_path() /
              (std::string("edgeflow-m2-") + name + "-" +
               std::to_string(static_cast<long long>(::getpid()))))
                 .string();
    std::error_code ec;
    fs::remove_all(g_root, ec);
    fs::create_directories(g_root, ec);
}

std::string write_bytes(const std::string& name, const std::string& data) {
    const std::string path = (fs::path(g_root) / name).string();
    std::ofstream stream(path, std::ios::binary);
    stream.write(data.data(), static_cast<std::streamsize>(data.size()));
    return path;
}

const M2FixtureCase* find_case(const char* name) {
    for (unsigned i = 0; i < M2_FIXTURE_CASE_COUNT; ++i) {
        if (std::strcmp(M2_CASES[i].name, name) == 0) return &M2_CASES[i];
    }
    return nullptr;
}

struct ManifestHolder {
    std::string model_id;
    std::string variant;
    std::string precision;
    std::string backend;
    std::string quality;
    std::string license;
    std::string format;
    std::string runtime_id;
    std::string required_precision;
    std::string required_backend;
    std::vector<std::string> ops;
    std::vector<const char*> op_ptrs;
    std::string artifact_path;
    std::string artifact_sha;
    uint64_t artifact_size = 0;
    int64_t version = 1;
    ef_model_artifact_t artifact{};
    ef_model_manifest_t manifest{};

    void build(int kind) {
        model_id = "trusted-model";
        variant = "fp32";
        precision = "fp32";
        backend = "cpu";
        quality = "full";
        license = "Apache-2.0";
        format = "pte";
        runtime_id = "";
        required_precision = "fp32";
        required_backend = "cpu";
        ops = {"aten::conv2d"};
        artifact_path = M2_ARTIFACT_PATH;
        if (kind == 1) {
            version = 1;
            artifact_sha = M2_ARTIFACT1_SHA;
            artifact_size = M2_ARTIFACT1_SIZE;
        } else {
            version = 2;
            artifact_sha = M2_ARTIFACT2_SHA;
            artifact_size = M2_ARTIFACT2_SIZE;
        }
        op_ptrs.clear();
        for (const std::string& op : ops) op_ptrs.push_back(op.c_str());
        std::memset(&artifact, 0, sizeof artifact);
        artifact.struct_size = sizeof artifact;
        artifact.struct_version = EF_MODEL_ARTIFACT_VERSION;
        artifact.path = artifact_path.c_str();
        artifact.size_bytes = artifact_size;
        std::memcpy(artifact.sha256, artifact_sha.c_str(), EF_MODEL_DIGEST_HEX + 1);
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
        manifest.sbom_ref = "";
        manifest.artifacts = &artifact;
        manifest.artifact_count = 1;
        manifest.input.struct_size = sizeof manifest.input;
        manifest.input.struct_version = EF_MODEL_TENSOR_CONTRACT_VERSION;
        manifest.input.dtype = EF_DTYPE_FLOAT32;
        manifest.input.rank = 3;
        manifest.input.dimensions[0] = 1;
        manifest.input.dimensions[1] = 3;
        manifest.input.dimensions[2] = 32;
        manifest.output.struct_size = sizeof manifest.output;
        manifest.output.struct_version = EF_MODEL_TENSOR_CONTRACT_VERSION;
        manifest.output.dtype = EF_DTYPE_FLOAT32;
        manifest.output.rank = 2;
        manifest.output.dimensions[0] = 1;
        manifest.output.dimensions[1] = 10;
        manifest.constraints.struct_size = sizeof manifest.constraints;
        manifest.constraints.struct_version = EF_MODEL_CONSTRAINTS_VERSION;
        manifest.constraints.format = format.c_str();
        manifest.constraints.min_abi_version = 1;
        manifest.constraints.min_runtime_major = 1;
        manifest.constraints.min_runtime_minor = 0;
        manifest.constraints.min_runtime_patch = 0;
        manifest.constraints.runtime_id = runtime_id.c_str();
        manifest.constraints.required_precision = required_precision.c_str();
        manifest.constraints.required_backend = required_backend.c_str();
        for (std::size_t i = 0; i < op_ptrs.size(); ++i) {
            manifest.constraints.required_ops[i] = op_ptrs[i];
        }
        manifest.constraints.required_op_count = static_cast<uint32_t>(op_ptrs.size());
        manifest.constraints.required_capabilities = EF_MODEL_CAP_CPU;
    }
};

struct SignedHolder {
    ManifestHolder manifest;
    std::string publisher_id;
    ef_trust_signature_t signatures[2]{};
    ef_signed_manifest_t signed_manifest{};

    void build(const M2FixtureCase& fixture) {
        manifest.build(fixture.manifest_kind);
        publisher_id = fixture.publisher_id;
        std::memset(signatures, 0, sizeof signatures);
        for (int i = 0; i < fixture.sig_count; ++i) {
            signatures[i].struct_size = sizeof signatures[i];
            signatures[i].struct_version = EF_TRUST_SIGNATURE_VERSION;
            std::snprintf(signatures[i].key_id, sizeof signatures[i].key_id, "%s",
                          fixture.key_ids[i]);
            signatures[i].algorithm = "ed25519";
            std::memcpy(signatures[i].signature, fixture.sigs[i], 64);
        }
        std::memset(&signed_manifest, 0, sizeof signed_manifest);
        signed_manifest.struct_size = sizeof signed_manifest;
        signed_manifest.struct_version = EF_TRUST_SIGNED_MANIFEST_VERSION;
        signed_manifest.manifest = &manifest.manifest;
        std::snprintf(signed_manifest.publisher_id, sizeof signed_manifest.publisher_id, "%s",
                      fixture.publisher_id);
        signed_manifest.metadata_version = fixture.metadata_version;
        signed_manifest.rollback_epoch = fixture.rollback_epoch;
        signed_manifest.issued_at_unix = fixture.issued_at;
        signed_manifest.expires_at_unix = fixture.expires_at;
        signed_manifest.signatures = signatures;
        signed_manifest.signature_count = static_cast<uint32_t>(fixture.sig_count);
    }
};

ef_trust_key_t make_key(const char* publisher, const char* key_id,
                        const unsigned char pub[32], int32_t state) {
    ef_trust_key_t key;
    std::memset(&key, 0, sizeof key);
    key.struct_size = sizeof key;
    key.struct_version = EF_TRUST_KEY_VERSION;
    std::snprintf(key.publisher_id, sizeof key.publisher_id, "%s", publisher);
    std::snprintf(key.key_id, sizeof key.key_id, "%s", key_id);
    key.algorithm = "ed25519";
    std::memcpy(key.public_key, pub, 32);
    key.key_state = state;
    return key;
}

struct StoreHolder {
    std::shared_ptr<TrustStore> store;
    std::string root;

    bool create(const std::vector<ef_trust_key_t>& keys, uint32_t min_sigs, int64_t skew,
                const std::string& root, std::string* error) {
        ef_trust_store_config_t config;
        std::memset(&config, 0, sizeof config);
        config.struct_size = sizeof config;
        config.struct_version = EF_TRUST_STORE_CONFIG_VERSION;
        config.storage_root = root.c_str();
        config.keys = keys.data();
        config.key_count = static_cast<uint32_t>(keys.size());
        config.min_signatures = min_sigs;
        config.max_clock_skew_seconds = skew;
        this->root = root;
        return TrustStore::create(&config, &store, error) == EF_OK;
    }
};

bool verify_with(TrustStore& store, SignedHolder& holder, int64_t now,
                 ef_trust_verdict_report_t* report) {
    std::memset(report, 0, sizeof *report);
    report->struct_size = sizeof *report;
    report->struct_version = EF_TRUST_VERDICT_VERSION;
    std::string error;
    ManifestData manifest;
    const ef_status_t status = store.verify(&holder.signed_manifest, now, report, &manifest, &error);
    return status == EF_OK;
}

// ---- TAR fixture builder ----
void write_octal(std::uint8_t* field, std::size_t length, std::uint64_t value) {
    std::memset(field, '0', length);
    field[length - 1] = '\0';
    std::size_t index = length - 2;
    while (value > 0 && index > 0) {
        field[index] = static_cast<std::uint8_t>('0' + (value & 7));
        value >>= 3;
        --index;
    }
}

void append_tar_entry(std::vector<std::uint8_t>& archive, const std::string& path,
                      const std::string& data, char type = '0',
                      std::uint64_t override_size = ~0ull) {
    std::uint8_t header[512];
    std::memset(header, 0, sizeof header);
    std::memcpy(header, path.data(), path.size() < 100 ? path.size() : 99);
    write_octal(header + 100, 8, 0644);
    write_octal(header + 108, 8, 0);
    write_octal(header + 116, 8, 0);
    const std::uint64_t size = override_size == ~0ull ? data.size() : override_size;
    write_octal(header + 124, 12, size);
    write_octal(header + 136, 12, 0);
    std::memset(header + 148, ' ', 8);
    header[156] = static_cast<std::uint8_t>(type);
    std::memcpy(header + 257, "ustar", 6);
    header[263] = '0';
    header[264] = '0';
    std::uint64_t checksum = 0;
    for (std::uint8_t byte : header) checksum += byte;
    write_octal(header + 148, 7, checksum);
    header[155] = ' ';
    archive.insert(archive.end(), header, header + 512);
    if (override_size == ~0ull) {
        const std::size_t padded = ((data.size() + 511) / 512) * 512;
        archive.insert(archive.end(), data.begin(), data.end());
        archive.resize(archive.size() + (padded - data.size()), 0);
    }
}

std::vector<std::uint8_t> finish_tar(std::vector<std::uint8_t> archive) {
    archive.resize(archive.size() + 1024, 0);
    return archive;
}

std::string write_tar(const std::string& name, const std::vector<std::uint8_t>& tar) {
    const std::string path = (fs::path(g_root) / name).string();
    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(tar.data()),
                 static_cast<std::streamsize>(tar.size()));
    return path;
}

int test_ed25519_vectors() {
    // RFC 8032 section 7.1 test vectors 1 (empty message) and 2 (message 0x72).
    const std::uint8_t pub1[32] = {
        0xd7, 0x5a, 0x98, 0x01, 0x82, 0xb1, 0x0a, 0xb7, 0xd5, 0x4b, 0xfe, 0xd3, 0xc9, 0x64, 0x07, 0x3a,
        0x0e, 0xe1, 0x72, 0xf3, 0xda, 0xa6, 0x23, 0x25, 0xaf, 0x02, 0x1a, 0x68, 0xf7, 0x07, 0x51, 0x1a};
    const std::uint8_t sig1[64] = {
        0xe5, 0x56, 0x43, 0x00, 0xc3, 0x60, 0xac, 0x72, 0x90, 0x86, 0xe2, 0xcc, 0x80, 0x6e, 0x82, 0x8a,
        0x84, 0x87, 0x7f, 0x1e, 0xb8, 0xe5, 0xd9, 0x74, 0xd8, 0x73, 0xe0, 0x65, 0x22, 0x49, 0x01, 0x55,
        0x5f, 0xb8, 0x82, 0x15, 0x90, 0xa3, 0x3b, 0xac, 0xc6, 0x1e, 0x39, 0x70, 0x1c, 0xf9, 0xb4, 0x6b,
        0xd2, 0x5b, 0xf5, 0xf0, 0x59, 0x5b, 0xbe, 0x24, 0x65, 0x51, 0x41, 0x43, 0x8e, 0x7a, 0x10, 0x0b};
    CHECK(edgeflow::trust::verify_ed25519(pub1, nullptr, 0, sig1));
    std::uint8_t bad_sig[64];
    std::memcpy(bad_sig, sig1, 64);
    bad_sig[0] ^= 1u;
    CHECK(!edgeflow::trust::verify_ed25519(pub1, nullptr, 0, bad_sig));
    const std::uint8_t msg2[1] = {0x72};
    const std::uint8_t pub2[32] = {
        0x3d, 0x40, 0x17, 0xc3, 0xe8, 0x43, 0x89, 0x5a, 0x92, 0xb7, 0x0a, 0xa7, 0x4d, 0x1b, 0x7e, 0xbc,
        0x9c, 0x98, 0x2c, 0xcf, 0x2e, 0xc4, 0x96, 0x8c, 0xc0, 0xcd, 0x55, 0xf1, 0x2a, 0xf4, 0x66, 0x0c};
    const std::uint8_t sig2[64] = {
        0x92, 0xa0, 0x09, 0xa9, 0xf0, 0xd4, 0xca, 0xb8, 0x72, 0x0e, 0x82, 0x0b, 0x5f, 0x64, 0x25, 0x40,
        0xa2, 0xb2, 0x7b, 0x54, 0x16, 0x50, 0x3f, 0x8f, 0xb3, 0x76, 0x22, 0x23, 0xeb, 0xdb, 0x69, 0xda,
        0x08, 0x5a, 0xc1, 0xe4, 0x3e, 0x15, 0x99, 0x6e, 0x45, 0x8f, 0x36, 0x13, 0xd0, 0xf1, 0x1d, 0x8c,
        0x38, 0x7b, 0x2e, 0xae, 0xb4, 0x30, 0x2a, 0xee, 0xb0, 0x0d, 0x29, 0x16, 0x12, 0xbb, 0x0c, 0x00};
    CHECK(edgeflow::trust::verify_ed25519(pub2, msg2, 1, sig2));
    const std::uint8_t wrong_msg[1] = {0x73};
    CHECK(!edgeflow::trust::verify_ed25519(pub2, wrong_msg, 1, sig2));
    return 0;
}

int test_manifest_fixture_and_payload() {
    ManifestHolder base;
    base.build(1);
    ManifestData data;
    std::string error;
    CHECK(edgeflow::model::manifest_from_public(&base.manifest, &data, &error) == EF_OK);
    CHECK(data.digest == M2_MANIFEST1_DIGEST);
    ManifestHolder second;
    second.build(2);
    ManifestData data2;
    CHECK(edgeflow::model::manifest_from_public(&second.manifest, &data2, &error) == EF_OK);
    CHECK(data2.digest == M2_MANIFEST2_DIGEST);

    const M2FixtureCase* fixture = find_case("BASE_VALID");
    CHECK(fixture != nullptr);
    SignedHolder holder;
    holder.build(*fixture);
    edgeflow::trust::SignedMeta meta;
    ef_trust_verdict_t verdict = EF_TRUST_VERDICT_MALFORMED;
    CHECK(edgeflow::trust::parse_signed_manifest(&holder.signed_manifest, &meta, &verdict,
                                                 &error) == EF_OK);
    const std::string payload = edgeflow::trust::build_signed_payload(meta);
    CHECK(payload.rfind("edgeflow.signed.manifest.v1\npublisher_id=acme-models\n", 0) == 0);
    CHECK(payload.find("manifest_sha256=" + data.digest + "\n") != std::string::npos);
    CHECK(payload.find("edgeflow.model.manifest.v1\n") != std::string::npos);
    CHECK(edgeflow::trust::metadata_digest_hex(meta).size() == 64);
    return 0;
}

int test_trust_signatures_and_verdicts() {
    reset_root("trust");
    const auto key_a = make_key("acme-models", "key-a", M2_PUBLIC_KEY_A, EF_TRUST_KEY_ACTIVE);
    const auto key_b = make_key("acme-models", "key-b", M2_PUBLIC_KEY_B, EF_TRUST_KEY_ACTIVE);
    StoreHolder store;
    std::string error;
    CHECK(store.create({key_a, key_b}, 1, 300, (fs::path(g_root) / "store").string(), &error));

    SignedHolder base;
    base.build(*find_case("BASE_VALID"));
    ef_trust_verdict_report_t report;
    CHECK(verify_with(*store.store, base, 1700000000, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_TRUSTED);
    CHECK(std::strcmp(report.reason, "trusted") == 0);
    CHECK(std::strcmp(report.publisher_id, "acme-models") == 0);
    CHECK(std::strcmp(report.key_id, "key-a") == 0);
    CHECK(std::strcmp(report.manifest_digest, M2_MANIFEST1_DIGEST) == 0);
    CHECK(report.valid_signatures == 1 && report.required_signatures == 1);

    // Forged signature byte flip -> UNTRUSTED.
    SignedHolder forged;
    forged.build(*find_case("BASE_VALID"));
    forged.signatures[0].signature[7] ^= 0x40;
    CHECK(verify_with(*store.store, forged, 1700000000, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_UNTRUSTED);

    // Wrong publisher binding (key-a only enrolled under acme-models).
    SignedHolder wrong_publisher;
    wrong_publisher.build(*find_case("WRONG_PUBLISHER"));
    CHECK(verify_with(*store.store, wrong_publisher, 1700000000, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_UNKNOWN_KEY);

    // Unauthorized key-d.
    SignedHolder unauthorized;
    unauthorized.build(*find_case("UNAUTHORIZED_KEY"));
    CHECK(verify_with(*store.store, unauthorized, 1700000000, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_UNKNOWN_KEY);

    // Signature over non-canonical payload whitespace.
    SignedHolder bad_canon;
    bad_canon.build(*find_case("BAD_CANON"));
    CHECK(verify_with(*store.store, bad_canon, 1700000000, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_UNTRUSTED);

    // Unsupported algorithm.
    SignedHolder bad_alg;
    bad_alg.build(*find_case("BASE_VALID"));
    bad_alg.signatures[0].algorithm = "rsa2048";
    CHECK(verify_with(*store.store, bad_alg, 1700000000, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_UNSUPPORTED_ALGORITHM);

    // Malformed envelope fields.
    SignedHolder malformed = base;
    malformed.signed_manifest.metadata_version = 0;
    CHECK(verify_with(*store.store, malformed, 1700000000, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_MALFORMED);
    malformed = base;
    malformed.signed_manifest.expires_at_unix = malformed.signed_manifest.issued_at_unix;
    CHECK(verify_with(*store.store, malformed, 1700000000, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_MALFORMED);
    malformed = base;
    malformed.signed_manifest.signature_count = 0;
    CHECK(verify_with(*store.store, malformed, 1700000000, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_MALFORMED);
    ManifestHolder invalid_manifest;
    invalid_manifest.build(1);
    invalid_manifest.manifest.version = 0;
    malformed = base;
    malformed.signed_manifest.manifest = &invalid_manifest.manifest;
    CHECK(verify_with(*store.store, malformed, 1700000000, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_MALFORMED);

    // Wrong model binding: valid signature from BASE but attached manifest is v2.
    SignedHolder wrong_model;
    wrong_model.build(*find_case("BASE_VALID"));
    ManifestHolder second;
    second.build(2);
    wrong_model.signed_manifest.manifest = &second.manifest;
    CHECK(verify_with(*store.store, wrong_model, 1700000000, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_UNTRUSTED);
    return 0;
}

int test_threshold_rotation() {
    reset_root("rotation");
    const auto key_a = make_key("acme-models", "key-a", M2_PUBLIC_KEY_A, EF_TRUST_KEY_ACTIVE);
    const auto key_b = make_key("acme-models", "key-b", M2_PUBLIC_KEY_B, EF_TRUST_KEY_ACTIVE);
    const auto key_a_revoked = make_key("acme-models", "key-a", M2_PUBLIC_KEY_A,
                                        EF_TRUST_KEY_REVOKED);

    // Threshold 2 requires two distinct valid signatures.
    StoreHolder threshold;
    std::string error;
    CHECK(threshold.create({key_a, key_b}, 2, 300, (fs::path(g_root) / "threshold").string(),
                           &error));
    SignedHolder v2;
    v2.build(*find_case("V2_VALID"));
    ef_trust_verdict_report_t report;
    CHECK(verify_with(*threshold.store, v2, 1700001000, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_TRUSTED);
    CHECK(report.valid_signatures == 2 && report.required_signatures == 2);

    StoreHolder threshold2;
    CHECK(threshold2.create({key_a, key_b}, 2, 300, (fs::path(g_root) / "threshold2").string(),
                            &error));
    SignedHolder one_sig;
    one_sig.build(*find_case("BASE_VALID")); // only key-a signature
    CHECK(verify_with(*threshold2.store, one_sig, 1700000000, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_THRESHOLD_FAILED);
    SignedHolder duplicate;
    duplicate.build(*find_case("V2_VALID"));
    duplicate.signed_manifest.signature_count = 2;
    duplicate.signatures[1] = duplicate.signatures[0];
    CHECK(verify_with(*threshold2.store, duplicate, 1700001000, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_THRESHOLD_FAILED);

    // Rotation: add key-b, revoke key-a.
    StoreHolder rotating;
    CHECK(rotating.create({key_a}, 1, 300, (fs::path(g_root) / "rotating").string(), &error));
    SignedHolder base;
    base.build(*find_case("BASE_VALID"));
    CHECK(verify_with(*rotating.store, base, 1700000000, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_TRUSTED);
    CHECK(rotating.store->update_roots(&key_b, 1, 1, &error) == EF_OK);
    CHECK(verify_with(*rotating.store, base, 1700000100, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_UNKNOWN_KEY);
    // Rotation keeps both keys with old key revoked.
    CHECK(rotating.store->update_roots(std::vector<ef_trust_key_t>{key_a_revoked, key_b}.data(), 2,
                                       1, &error) == EF_OK);
    CHECK(verify_with(*rotating.store, base, 1700000100, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_REVOKED);
    SignedHolder v2_b;
    v2_b.build(*find_case("V2_B_SIGNED"));
    CHECK(verify_with(*rotating.store, v2_b, 1700001000, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_TRUSTED);
    CHECK(std::strcmp(report.key_id, "key-b") == 0);

    // Invalid rotations rejected.
    ef_trust_key_t bad_alg = key_a;
    bad_alg.algorithm = "ed448";
    CHECK(rotating.store->update_roots(&bad_alg, 1, 1, &error) == EF_NOT_SUPPORTED);
    ef_trust_key_t zero_key = key_a;
    std::memset(zero_key.public_key, 0, sizeof zero_key.public_key);
    CHECK(rotating.store->update_roots(&zero_key, 1, 1, &error) == EF_INVALID_ARGUMENT);
    ef_trust_key_t duplicate_keys[2] = {key_a, key_a};
    CHECK(rotating.store->update_roots(duplicate_keys, 2, 1, &error) == EF_INVALID_ARGUMENT);
    CHECK(rotating.store->update_roots(&key_a, 1, 0, &error) == EF_INVALID_ARGUMENT);
    CHECK(rotating.store->update_roots(&key_a, 1, 2, &error) == EF_INVALID_ARGUMENT);
    return 0;
}

int test_freshness_replay_rollback_clock() {
    reset_root("freshness");
    const auto key_a = make_key("acme-models", "key-a", M2_PUBLIC_KEY_A, EF_TRUST_KEY_ACTIVE);
    const auto key_b = make_key("acme-models", "key-b", M2_PUBLIC_KEY_B, EF_TRUST_KEY_ACTIVE);
    std::string error;
    ef_trust_verdict_report_t report;

    auto make_store = [&](const char* name, StoreHolder* out) -> bool {
        return out->create({key_a, key_b}, 1, 300, (fs::path(g_root) / name).string(), &error);
    };

    // Expiry boundary with fake clock.
    StoreHolder boundary;
    CHECK(make_store("boundary", &boundary));
    SignedHolder base;
    base.build(*find_case("BASE_VALID"));
    CHECK(verify_with(*boundary.store, base, 1700086400, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_TRUSTED);
    StoreHolder expired_store;
    CHECK(make_store("expired", &expired_store));
    CHECK(verify_with(*expired_store.store, base, 1700086401, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_EXPIRED);

    // Future-dated beyond skew vs within skew.
    SignedHolder future;
    future.build(*find_case("FUTURE"));
    StoreHolder future_store;
    CHECK(make_store("future", &future_store));
    CHECK(verify_with(*future_store.store, future, 1700000500, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_NOT_YET_VALID);
    StoreHolder skew_store;
    CHECK(make_store("skew", &skew_store));
    CHECK(verify_with(*skew_store.store, future, 1700004700, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_TRUSTED);

    // Monotonic updates, idempotent replay, conflicts, stale replay, epoch floor.
    StoreHolder main_store;
    CHECK(make_store("main", &main_store));
    CHECK(verify_with(*main_store.store, base, 1700000000, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_TRUSTED);
    SignedHolder alt;
    alt.build(*find_case("ALT_V1_MANIFEST2"));
    CHECK(verify_with(*main_store.store, alt, 1700000000, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_CONFLICT);
    CHECK(verify_with(*main_store.store, base, 1700000000, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_TRUSTED); // same version/digest idempotent
    SignedHolder v2;
    v2.build(*find_case("V2_VALID"));
    CHECK(verify_with(*main_store.store, v2, 1700001000, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_TRUSTED);
    CHECK(verify_with(*main_store.store, base, 1700001100, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_REPLAY);
    CHECK(verify_with(*main_store.store, v2, 1700001200, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_TRUSTED); // idempotent same version/digest
    SignedHolder low_epoch;
    low_epoch.build(*find_case("LOW_EPOCH"));
    CHECK(verify_with(*main_store.store, low_epoch, 1700002000, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_ROLLBACK_REJECTED);

    // Clock rollback guard + durable state across restart.
    StoreHolder clock_store;
    CHECK(make_store("clock", &clock_store));
    SignedHolder clock_new;
    clock_new.build(*find_case("CLOCK_NEW"));
    CHECK(verify_with(*clock_store.store, clock_new, 1700002000, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_TRUSTED);
    SignedHolder clock_next;
    clock_next.build(*find_case("CLOCK_NEXT"));
    CHECK(verify_with(*clock_store.store, clock_next, 1700000500, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_CLOCK_ROLLBACK);

    ef_trust_state_t state;
    std::memset(&state, 0, sizeof state);
    state.struct_size = sizeof state;
    state.struct_version = EF_TRUST_STATE_VERSION;
    CHECK(clock_store.store->get_state("acme-models", &state, &error) == EF_OK);
    CHECK(state.metadata_version == 6 && state.rollback_epoch == 6);
    CHECK(state.last_observed_time == 1700002000);
    const std::string digest_before = state.metadata_digest;
    clock_store.store.reset();
    StoreHolder reopened;
    CHECK(make_store("clock", &reopened));
    CHECK(verify_with(*reopened.store, base, 1700000500, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_REPLAY); // durable floor across restart
    CHECK(reopened.store->get_state("acme-models", &state, &error) == EF_OK);
    CHECK(state.metadata_version == 6 && state.metadata_digest == digest_before);

    // Explicit owner recovery reset restores acceptance.
    uint64_t prev_mv = 0, prev_epoch = 0;
    CHECK(reopened.store->reset_state(0, &prev_mv, &prev_epoch, &error) == EF_INVALID_ARGUMENT);
    CHECK(reopened.store->reset_state(EF_TRUST_RESET_APPROVED, &prev_mv, &prev_epoch, &error) ==
          EF_OK);
    CHECK(prev_mv == 6 && prev_epoch == 6);
    CHECK(verify_with(*reopened.store, base, 1700000500, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_TRUSTED);

    // Corrupt durable trust state fails closed until explicit recovery reset.
    StoreHolder corrupt;
    CHECK(make_store("corrupt", &corrupt));
    {
        std::ofstream stream((fs::path(g_root) / "corrupt" / "trust.meta").string(),
                             std::ios::binary | std::ios::trunc);
        stream << "corrupt trust state\n";
    }
    StoreHolder corrupt_reopened;
    CHECK(make_store("corrupt", &corrupt_reopened));
    CHECK(verify_with(*corrupt_reopened.store, base, 1700000000, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_POLICY_REJECTED);
    CHECK(corrupt_reopened.store->get_state("acme-models", &state, &error) == EF_INVALID_STATE);
    CHECK(corrupt_reopened.store->reset_state(EF_TRUST_RESET_APPROVED, &prev_mv, &prev_epoch,
                                              &error) == EF_OK);
    CHECK(verify_with(*corrupt_reopened.store, base, 1700000000, &report));
    CHECK(report.verdict == EF_TRUST_VERDICT_TRUSTED);
    return 0;
}

int test_integrity() {
    reset_root("integrity");
    const std::string payload = "edgeflow-model-shared-payload";
    const std::string path = write_bytes("artifact.bin", payload);
    ef_integrity_result_t result;
    std::string error;
    CHECK(edgeflow::trust::verify_file_integrity(path, payload.size(), M2_ARTIFACT1_SHA, &result,
                                                 &error) == EF_OK);
    CHECK(result.verified == 1);
    CHECK(result.expected_size == payload.size() && result.actual_size == payload.size());
    CHECK(std::strcmp(result.actual_sha256, M2_ARTIFACT1_SHA) == 0);

    // Single-byte tamper: size matches, digest fails.
    std::string tampered = payload;
    tampered[10] ^= 0x01;
    const std::string tampered_path = write_bytes("tampered.bin", tampered);
    CHECK(edgeflow::trust::verify_file_integrity(tampered_path, payload.size(), M2_ARTIFACT1_SHA,
                                                 &result, &error) == EF_OK);
    CHECK(result.verified == 0);
    CHECK(result.actual_size == payload.size());
    CHECK(std::strcmp(result.actual_sha256, M2_ARTIFACT1_SHA) != 0);

    // Truncated (one byte short) and extra byte both fail exact size.
    const std::string truncated_path = write_bytes("truncated.bin", payload.substr(0, payload.size() - 1));
    CHECK(edgeflow::trust::verify_file_integrity(truncated_path, payload.size(), M2_ARTIFACT1_SHA,
                                                 &result, &error) == EF_OK);
    CHECK(result.verified == 0 && result.actual_size == payload.size() - 1);
    const std::string extra_path = write_bytes("extra.bin", payload + "x");
    CHECK(edgeflow::trust::verify_file_integrity(extra_path, payload.size(), M2_ARTIFACT1_SHA,
                                                 &result, &error) == EF_OK);
    CHECK(result.verified == 0 && result.actual_size == payload.size() + 1);

    CHECK(edgeflow::trust::verify_file_integrity((fs::path(g_root) / "missing.bin").string(),
                                                 payload.size(), M2_ARTIFACT1_SHA, &result,
                                                 &error) == EF_NOT_FOUND);
    CHECK(edgeflow::trust::verify_file_integrity(path, payload.size(), "not-a-digest", &result,
                                                 &error) == EF_INVALID_ARGUMENT);

    // Large streaming fixture (16 MiB): bounded 64 KiB buffer, exact SHA-256.
    std::string large(16u * 1024u * 1024u, '\0');
    for (std::size_t i = 0; i < large.size(); ++i) {
        large[i] = static_cast<char>((i * 31u + (i >> 8)) & 0xffu);
    }
    const std::string large_path = write_bytes("large.bin", large);
    edgeflow::model::Sha256 hasher;
    hasher.update(large.data(), large.size());
    const std::string large_sha = hasher.hex_digest();
    const auto large_start = std::chrono::steady_clock::now();
    CHECK(edgeflow::trust::verify_file_integrity(large_path, large.size(), large_sha, &result,
                                                 &error) == EF_OK);
    const auto large_end = std::chrono::steady_clock::now();
    const double large_ms =
        std::chrono::duration<double, std::milli>(large_end - large_start).count();
    CHECK(result.verified == 1 && result.actual_size == large.size());
    std::printf("TRUST_METRIC large_integrity_bytes=%zu\n", large.size());
    std::printf("TRUST_METRIC large_integrity_ms=%.3f\n", large_ms);
    return 0;
}

int test_archive_extraction() {
    reset_root("archive");
    const std::string payload = "edgeflow-model-shared-payload";
    const std::string staging = (fs::path(g_root) / "staging").string();
    std::vector<ExpectedFile> expected = {{M2_ARTIFACT_PATH, payload.size(), M2_ARTIFACT1_SHA}};
    edgeflow::trust::Extraction extraction;
    std::string error;

    auto staging_count = [&]() -> std::size_t {
        std::error_code ec;
        if (!fs::exists(staging, ec)) return 0;
        std::size_t count = 0;
        for (fs::directory_iterator it(staging, ec), end; !ec && it != end; it.increment(ec)) {
            ++count;
        }
        return count;
    };

    // Normal bundle extraction byte-for-byte.
    std::vector<std::uint8_t> tar;
    append_tar_entry(tar, M2_ARTIFACT_PATH, payload);
    tar = finish_tar(tar);
    const std::string archive = write_tar("valid.tar", tar);
    CHECK(edgeflow::trust::extract_tar_bundle(archive, staging, expected, &extraction, &error) ==
          EF_OK);
    CHECK(extraction.files.size() == 1);
    CHECK(fs::exists((fs::path(extraction.staging_dir) / M2_ARTIFACT_PATH).string()));
    {
        std::ifstream stream((fs::path(extraction.staging_dir) / M2_ARTIFACT_PATH).string(),
                             std::ios::binary);
        std::string extracted((std::istreambuf_iterator<char>(stream)),
                              std::istreambuf_iterator<char>());
        CHECK(extracted == payload);
    }
    std::error_code remove_ec;
    fs::remove_all(extraction.staging_dir, remove_ec);
    CHECK(staging_count() == 0);

    // Nested path extraction.
    std::vector<ExpectedFile> nested_expected = {{"sub/model.pte", payload.size(), M2_ARTIFACT1_SHA}};
    std::vector<std::uint8_t> nested;
    append_tar_entry(nested, "sub/model.pte", payload);
    nested = finish_tar(nested);
    CHECK(edgeflow::trust::extract_tar_bundle(write_tar("nested.tar", nested), staging,
                                              nested_expected, &extraction, &error) == EF_OK);
    CHECK(fs::exists((fs::path(extraction.staging_dir) / "sub/model.pte").string()));
    fs::remove_all(extraction.staging_dir, remove_ec);

    auto expect_archive_reject = [&](const char* name, const std::vector<std::uint8_t>& bad,
                                     const std::vector<ExpectedFile>& exp, const ArchiveLimits& limits = ArchiveLimits{}) -> bool {
        const std::string bad_path = write_tar(name, bad);
        edgeflow::trust::Extraction local;
        std::string local_error;
        const ef_status_t status =
            edgeflow::trust::extract_tar_bundle(bad_path, staging, exp, &local, &local_error, limits);
        if (status != EF_ARCHIVE_REJECTED) {
            std::fprintf(stderr, "archive case %s expected EF_ARCHIVE_REJECTED, got %d (%s)\n",
                         name, static_cast<int>(status), local_error.c_str());
            return false;
        }
        if (staging_count() != 0) {
            std::fprintf(stderr, "archive case %s left staging data behind\n", name);
            return false;
        }
        return true;
    };

    // Path traversal / unsafe path rejections (sentinel outside staging unchanged).
    const std::string sentinel = write_bytes("sentinel.dat", "outside-staging");
    const char* bad_paths[] = {"../evil.pte", "/abs.pte", "a/../b.pte", "a\\b.pte", "C:evil.pte",
                               "a//b.pte", "./model.pte", "dir/", "CON/model.pte"};
    for (const char* bad_path : bad_paths) {
        std::vector<std::uint8_t> bad;
        append_tar_entry(bad, bad_path, payload);
        bad = finish_tar(bad);
        CHECK(expect_archive_reject("traversal.tar", bad, expected));
    }
    {
        std::ifstream stream(sentinel, std::ios::binary);
        std::string content((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
        CHECK(content == "outside-staging");
    }
    // Duplicate normalized path.
    {
        std::vector<std::uint8_t> bad;
        append_tar_entry(bad, M2_ARTIFACT_PATH, payload);
        append_tar_entry(bad, M2_ARTIFACT_PATH, payload);
        bad = finish_tar(bad);
        CHECK(expect_archive_reject("duplicate.tar", bad, expected));
    }
    // Link and special entry types rejected.
    for (char type : {'1', '2', '3', '4', '5', '6', '7'}) {
        std::vector<std::uint8_t> bad;
        append_tar_entry(bad, M2_ARTIFACT_PATH, payload, type);
        bad = finish_tar(bad);
        CHECK(expect_archive_reject("type.tar", bad, expected));
    }
    // Long path, excessive depth, reserved name.
    {
        std::vector<std::uint8_t> bad;
        append_tar_entry(bad, std::string(140, 'a') + "/m.pte", payload);
        bad = finish_tar(bad);
        CHECK(expect_archive_reject("longpath.tar", bad, expected));
    }
    {
        std::vector<std::uint8_t> bad;
        append_tar_entry(bad, "a/b/c/d/e/f/g/h/i/model.pte", payload);
        bad = finish_tar(bad);
        CHECK(expect_archive_reject("depth.tar", bad, expected));
    }
    // Bad header checksum / malformed magic / truncated archive.
    {
        std::vector<std::uint8_t> bad;
        append_tar_entry(bad, M2_ARTIFACT_PATH, payload);
        bad = finish_tar(bad);
        bad[150] ^= 0x01; // mutate checksum field
        CHECK(expect_archive_reject("checksum.tar", bad, expected));
    }
    {
        std::vector<std::uint8_t> bad;
        append_tar_entry(bad, M2_ARTIFACT_PATH, payload);
        bad = finish_tar(bad);
        bad[257] = 'g'; // unrecognized magic
        CHECK(expect_archive_reject("magic.tar", bad, expected));
    }
    {
        std::vector<std::uint8_t> bad;
        append_tar_entry(bad, M2_ARTIFACT_PATH, payload);
        bad.resize(512 + 100); // header declares 29 bytes of data; archive cut mid-data
        CHECK(expect_archive_reject("truncated.tar", bad, expected));
    }
    {
        std::vector<std::uint8_t> bad(200, 0);
        CHECK(expect_archive_reject("tiny.tar", bad, expected));
    }
    // Archive containing unexpected extra entry / missing expected entry.
    {
        std::vector<std::uint8_t> bad;
        append_tar_entry(bad, M2_ARTIFACT_PATH, payload);
        append_tar_entry(bad, "extra.bin", "extra");
        bad = finish_tar(bad);
        CHECK(expect_archive_reject("extra.tar", bad, expected));
    }
    {
        std::vector<std::uint8_t> bad;
        append_tar_entry(bad, "other.pte", payload);
        bad = finish_tar(bad);
        CHECK(expect_archive_reject("missing.tar", bad, expected));
    }
    // Oversized declared entry (limits checked before reading declared data).
    {
        std::vector<std::uint8_t> bad;
        append_tar_entry(bad, M2_ARTIFACT_PATH, "", '0',
                         EF_BUNDLE_MAX_ENTRY_BYTES + 1);
        bad = finish_tar(bad);
        CHECK(expect_archive_reject("oversized.tar", bad, expected));
    }
    // Excessive entry count.
    {
        std::vector<std::uint8_t> bad;
        for (unsigned i = 0; i <= EF_BUNDLE_MAX_ENTRIES; ++i) {
            append_tar_entry(bad, "f" + std::to_string(i) + ".bin", "x");
        }
        bad = finish_tar(bad);
        CHECK(expect_archive_reject("many.tar", bad, expected));
    }
    // Custom limits: total expanded size limit.
    {
        ArchiveLimits limits;
        limits.max_entry_bytes = 100;
        limits.max_total_bytes = 150;
        std::vector<std::uint8_t> bad;
        append_tar_entry(bad, "a.bin", std::string(100, 'a'));
        append_tar_entry(bad, "b.bin", std::string(100, 'b'));
        bad = finish_tar(bad);
        std::vector<ExpectedFile> exp;
        exp.push_back({"a.bin", 100,
                       edgeflow::model::Sha256().hex_digest()});
        // Expect rejection for total size before inventory/digest concerns.
        const std::string bad_path = write_tar("total.tar", bad);
        edgeflow::trust::Extraction local;
        std::string local_error;
        CHECK(edgeflow::trust::extract_tar_bundle(bad_path, staging, exp, &local, &local_error,
                                                  limits) == EF_ARCHIVE_REJECTED);
        CHECK(staging_count() == 0);
    }
    // Wrong content with matching size: extraction digest mismatch -> EF_INTEGRITY + cleanup.
    {
        std::string wrong = payload;
        wrong[3] ^= 0x20;
        std::vector<std::uint8_t> bad;
        append_tar_entry(bad, M2_ARTIFACT_PATH, wrong);
        bad = finish_tar(bad);
        const std::string bad_path = write_tar("bad_digest.tar", bad);
        edgeflow::trust::Extraction local;
        std::string local_error;
        CHECK(edgeflow::trust::extract_tar_bundle(bad_path, staging, expected, &local, &local_error) ==
              EF_INTEGRITY);
        CHECK(staging_count() == 0);
    }
    // Multi-file inventory partial failure: one of two expected files missing ->
    // rejected in preflight before any file is written.
    {
        std::vector<std::uint8_t> bad;
        append_tar_entry(bad, "a.bin", "aaaa");
        bad = finish_tar(bad);
        std::vector<ExpectedFile> exp = {
            {"a.bin", 4, edgeflow::model::Sha256().hex_digest()}, {"b.bin", 5, M2_ARTIFACT1_SHA}};
        CHECK(expect_archive_reject("multi_missing.tar", bad, exp));
    }
    return 0;
}

}  // namespace

int main() {
    int failures = 0;
    failures += test_ed25519_vectors();
    failures += test_manifest_fixture_and_payload();
    failures += test_trust_signatures_and_verdicts();
    failures += test_threshold_rotation();
    failures += test_freshness_replay_rollback_clock();
    failures += test_integrity();
    failures += test_archive_extraction();
    if (failures != 0) {
        std::fprintf(stderr, "TRUST UNIT: %d test group(s) failed\n", failures);
        return 1;
    }
    std::printf("TRUST INTEGRITY UNIT OK: ed25519, trust roots/rotation/freshness, integrity, archive hardening\n");
    return 0;
}
