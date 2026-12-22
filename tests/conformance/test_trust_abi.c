/* M2 adversarial conformance — public C11 ABI only (core/include/edgeflow/*.h).
 *
 * Exercises trust roots, Ed25519 known answers, signed metadata verdicts,
 * freshness/replay/rollback/clock policy, durable state recovery, streaming
 * integrity, hardened TAR bundle extraction, and the verified import-to-install
 * order through ef_model_import_signed. Prints machine-readable M2_CASE lines
 * consumed by scripts/run_m2_trust_gate.py.
 */
#include <edgeflow/edgeflow.h>
#include "fixtures/m2_trust_fixtures.h"

#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(condition)                                                          \
    do {                                                                          \
        if (!(condition)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s (last error: \"%s\")\n", __FILE__,    \
                    __LINE__, #condition, ef_last_error_message());               \
            return 1;                                                             \
        }                                                                         \
    } while (0)

#define PASS_CASE(name) printf("M2_CASE %s PASS\n", name)

static const char* kPayload1 = "edgeflow-model-payload-v1";
static const char* kPayload2 = "edgeflow-model-payload-v2";
static const char* kPayloadShared = "edgeflow-model-shared-payload";
static const char* kSha1 = "9b1b2aea48be20261116fb79ba63e870c6234af354583facf8485a1df2447ed4";
static const char* kSha2 = "b25e7783da21a231cf91afcecdf0c560b6915c279fc88a23491f6edd7c05c24d";

typedef struct {
    char model_id[65];
    char variant[33];
    char precision[17];
    char backend[17];
    char quality[17];
    char license[33];
    char format[17];
    char runtime_id[33];
    char required_precision[17];
    char required_backend[17];
    const char* ops[4];
    uint32_t op_count;
    uint64_t capabilities;
    char artifact_path[EF_MODEL_ARTIFACT_PATH_MAX + 1];
    char artifact_sha[EF_MODEL_DIGEST_HEX + 1];
    uint64_t artifact_size;
    int64_t version;
    ef_model_artifact_t artifact;
    ef_model_manifest_t manifest;
} ManifestHold;

static void manifest_hold_init(ManifestHold* h, const char* model_id, int64_t version,
                               const char* artifact_path, const char* sha, uint64_t size) {
    memset(h, 0, sizeof *h);
    snprintf(h->model_id, sizeof h->model_id, "%s", model_id);
    snprintf(h->variant, sizeof h->variant, "%s", "fp32");
    snprintf(h->precision, sizeof h->precision, "%s", "fp32");
    snprintf(h->backend, sizeof h->backend, "%s", "cpu");
    snprintf(h->quality, sizeof h->quality, "%s", "full");
    snprintf(h->license, sizeof h->license, "%s", "Apache-2.0");
    snprintf(h->format, sizeof h->format, "%s", "pte");
    snprintf(h->runtime_id, sizeof h->runtime_id, "%s", "");
    snprintf(h->required_precision, sizeof h->required_precision, "%s", "fp32");
    snprintf(h->required_backend, sizeof h->required_backend, "%s", "cpu");
    h->ops[0] = "aten::conv2d";
    h->op_count = 1;
    h->capabilities = EF_MODEL_CAP_CPU;
    snprintf(h->artifact_path, sizeof h->artifact_path, "%s", artifact_path);
    snprintf(h->artifact_sha, sizeof h->artifact_sha, "%s", sha);
    h->artifact_size = size;
    h->version = version;

    memset(&h->artifact, 0, sizeof h->artifact);
    h->artifact.struct_size = sizeof h->artifact;
    h->artifact.struct_version = EF_MODEL_ARTIFACT_VERSION;
    h->artifact.path = h->artifact_path;
    h->artifact.size_bytes = size;
    memcpy(h->artifact.sha256, sha, EF_MODEL_DIGEST_HEX + 1);

    ef_model_manifest_t* m = &h->manifest;
    memset(m, 0, sizeof *m);
    m->struct_size = sizeof *m;
    m->struct_version = EF_MODEL_MANIFEST_VERSION;
    m->schema_version = EF_MODEL_MANIFEST_SCHEMA_VERSION;
    m->model_id = h->model_id;
    m->version = version;
    m->variant = h->variant;
    m->precision = h->precision;
    m->backend = h->backend;
    m->quality = h->quality;
    m->license = h->license;
    m->sbom_ref = "";
    m->artifacts = &h->artifact;
    m->artifact_count = 1;
    m->input.struct_size = sizeof m->input;
    m->input.struct_version = EF_MODEL_TENSOR_CONTRACT_VERSION;
    m->input.dtype = EF_DTYPE_FLOAT32;
    m->input.rank = 3;
    m->input.dimensions[0] = 1;
    m->input.dimensions[1] = 3;
    m->input.dimensions[2] = 32;
    m->output.struct_size = sizeof m->output;
    m->output.struct_version = EF_MODEL_TENSOR_CONTRACT_VERSION;
    m->output.dtype = EF_DTYPE_FLOAT32;
    m->output.rank = 2;
    m->output.dimensions[0] = 1;
    m->output.dimensions[1] = 10;
    m->constraints.struct_size = sizeof m->constraints;
    m->constraints.struct_version = EF_MODEL_CONSTRAINTS_VERSION;
    m->constraints.format = h->format;
    m->constraints.min_abi_version = 1;
    m->constraints.min_runtime_major = 1;
    m->constraints.min_runtime_minor = 0;
    m->constraints.min_runtime_patch = 0;
    m->constraints.runtime_id = h->runtime_id;
    m->constraints.required_precision = h->required_precision;
    m->constraints.required_backend = h->required_backend;
    for (uint32_t i = 0; i < h->op_count; ++i) m->constraints.required_ops[i] = h->ops[i];
    m->constraints.required_op_count = h->op_count;
    m->constraints.required_capabilities = h->capabilities;
}

static void manifest_hold_fixture(ManifestHold* h, int kind) {
    if (kind == 1) {
        manifest_hold_init(h, "trusted-model", 1, M2_ARTIFACT_PATH, M2_ARTIFACT1_SHA,
                           M2_ARTIFACT1_SIZE);
    } else {
        manifest_hold_init(h, "trusted-model", 2, M2_ARTIFACT_PATH, M2_ARTIFACT2_SHA,
                           M2_ARTIFACT2_SIZE);
    }
}

typedef struct {
    const M2FixtureCase* fixture;
    ManifestHold manifest;
    ef_trust_signature_t signatures[2];
    ef_signed_manifest_t signed_manifest;
} SignedHold;

static const M2FixtureCase* find_case(const char* name) {
    for (unsigned i = 0; i < M2_FIXTURE_CASE_COUNT; ++i) {
        if (strcmp(M2_CASES[i].name, name) == 0) return &M2_CASES[i];
    }
    return NULL;
}

static void signed_hold_init(SignedHold* hold, const char* case_name) {
    memset(hold, 0, sizeof *hold);
    const M2FixtureCase* fixture = find_case(case_name);
    hold->fixture = fixture;
    manifest_hold_fixture(&hold->manifest, fixture->manifest_kind);
    for (int i = 0; i < fixture->sig_count; ++i) {
        hold->signatures[i].struct_size = sizeof hold->signatures[i];
        hold->signatures[i].struct_version = EF_TRUST_SIGNATURE_VERSION;
        snprintf(hold->signatures[i].key_id, sizeof hold->signatures[i].key_id, "%s",
                 fixture->key_ids[i]);
        hold->signatures[i].algorithm = "ed25519";
        memcpy(hold->signatures[i].signature, fixture->sigs[i], 64);
    }
    ef_signed_manifest_t* sm = &hold->signed_manifest;
    sm->struct_size = sizeof *sm;
    sm->struct_version = EF_TRUST_SIGNED_MANIFEST_VERSION;
    sm->manifest = &hold->manifest.manifest;
    snprintf(sm->publisher_id, sizeof sm->publisher_id, "%s", fixture->publisher_id);
    sm->metadata_version = fixture->metadata_version;
    sm->rollback_epoch = fixture->rollback_epoch;
    sm->issued_at_unix = fixture->issued_at;
    sm->expires_at_unix = fixture->expires_at;
    sm->signatures = hold->signatures;
    sm->signature_count = (uint32_t)fixture->sig_count;
}

static void key_init(ef_trust_key_t* key, const char* publisher, const char* key_id,
                     const unsigned char pub[32], int32_t state) {
    memset(key, 0, sizeof *key);
    key->struct_size = sizeof *key;
    key->struct_version = EF_TRUST_KEY_VERSION;
    snprintf(key->publisher_id, sizeof key->publisher_id, "%s", publisher);
    snprintf(key->key_id, sizeof key->key_id, "%s", key_id);
    key->algorithm = "ed25519";
    memcpy(key->public_key, pub, 32);
    key->key_state = state;
}

static ef_trust_store_t* create_store(const char* root, const ef_trust_key_t* keys,
                                      uint32_t key_count, uint32_t min_sigs, int64_t skew) {
    ef_trust_store_config_t config;
    memset(&config, 0, sizeof config);
    config.struct_size = sizeof config;
    config.struct_version = EF_TRUST_STORE_CONFIG_VERSION;
    config.storage_root = root;
    config.keys = keys;
    config.key_count = key_count;
    config.min_signatures = min_sigs;
    config.max_clock_skew_seconds = skew;
    ef_trust_store_t* store = NULL;
    if (ef_trust_store_create(&config, &store) != EF_OK) return NULL;
    return store;
}

static void verdict_init(ef_trust_verdict_report_t* report) {
    memset(report, 0, sizeof *report);
    report->struct_size = sizeof *report;
    report->struct_version = EF_TRUST_VERDICT_VERSION;
}

static ef_trust_verdict_t verify_case(ef_trust_store_t* store, const char* case_name,
                                      int64_t now, ef_trust_verdict_report_t* report) {
    SignedHold hold;
    signed_hold_init(&hold, case_name);
    verdict_init(report);
    if (ef_trust_verify_manifest(store, &hold.signed_manifest, now, report) != EF_OK) {
        return (ef_trust_verdict_t)0;
    }
    return report->verdict;
}

static void record_init(ef_model_record_t* record) {
    memset(record, 0, sizeof *record);
    record->struct_size = sizeof *record;
    record->struct_version = EF_MODEL_RECORD_VERSION;
}

static int write_text(const char* path, const char* content) {
    FILE* file = fopen(path, "wb");
    if (!file) return 0;
    const size_t len = strlen(content);
    const int ok = fwrite(content, 1, len, file) == len;
    fclose(file);
    return ok;
}

/* ---- minimal TAR writer for adversarial fixtures ---- */
typedef struct {
    unsigned char* data;
    size_t len;
    size_t cap;
} TarBuf;

static void tar_reserve(TarBuf* tar, size_t extra) {
    if (tar->len + extra <= tar->cap) return;
    size_t cap = tar->cap ? tar->cap * 2 : 4096;
    while (cap < tar->len + extra) cap *= 2;
    unsigned char* next = (unsigned char*)realloc(tar->data, cap);
    tar->data = next;
    tar->cap = cap;
}

static void tar_octal(unsigned char* field, size_t length, unsigned long long value) {
    memset(field, '0', length);
    field[length - 1] = '\0';
    size_t index = length - 2;
    while (value > 0 && index > 0) {
        field[index] = (unsigned char)('0' + (value & 7));
        value >>= 3;
        --index;
    }
}

static void tar_append(TarBuf* tar, const char* path, const char* data, size_t size,
                       char type, unsigned long long override_size, int corrupt_checksum) {
    unsigned char header[512];
    memset(header, 0, sizeof header);
    const size_t path_len = strlen(path);
    memcpy(header, path, path_len < 100 ? path_len : 99);
    tar_octal(header + 100, 8, 0644);
    tar_octal(header + 108, 8, 0);
    tar_octal(header + 116, 8, 0);
    const unsigned long long declared = override_size ? override_size : (unsigned long long)size;
    tar_octal(header + 124, 12, declared);
    tar_octal(header + 136, 12, 0);
    memset(header + 148, ' ', 8);
    header[156] = (unsigned char)type;
    memcpy(header + 257, "ustar", 6);
    header[263] = '0';
    header[264] = '0';
    unsigned long long checksum = 0;
    for (size_t i = 0; i < sizeof header; ++i) checksum += header[i];
    if (corrupt_checksum) checksum ^= 7ull;
    tar_octal(header + 148, 7, checksum);
    header[155] = ' ';
    tar_reserve(tar, 512);
    memcpy(tar->data + tar->len, header, 512);
    tar->len += 512;
    if (!override_size) {
        const size_t padded = ((size + 511) / 512) * 512;
        tar_reserve(tar, padded);
        memcpy(tar->data + tar->len, data, size);
        memset(tar->data + tar->len + size, 0, padded - size);
        tar->len += padded;
    }
}

static void tar_finish(TarBuf* tar) {
    tar_reserve(tar, 1024);
    memset(tar->data + tar->len, 0, 1024);
    tar->len += 1024;
}

static int write_tar_file(const char* path, TarBuf* tar) {
    FILE* file = fopen(path, "wb");
    if (!file) return 0;
    const int ok = fwrite(tar->data, 1, tar->len, file) == tar->len;
    fclose(file);
    return ok;
}

static size_t dir_count(const char* path) {
    DIR* dir = opendir(path);
    if (!dir) return 0;
    size_t count = 0;
    struct dirent* entry;
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        ++count;
    }
    closedir(dir);
    return count;
}

typedef struct {
    ef_model_registry_t* registry;
    ef_trust_store_t* trust;
    SignedHold* v2;
    const char* base;
    const char* staging_dir_path;
} BundleCtx;

static int expect_bundle_rejected(BundleCtx* ctx, const char* name, TarBuf* bad,
                                  ef_status_t expected, int64_t now) {
    char bad_path[512];
    snprintf(bad_path, sizeof bad_path, "%s/%s.tar", ctx->base, name);
    if (!write_tar_file(bad_path, bad)) return 0;
    ef_model_record_t record;
    record_init(&record);
    ef_trust_verdict_report_t report;
    verdict_init(&report);
    const ef_status_t status = ef_model_import_signed(
        ctx->registry, ctx->trust, &ctx->v2->signed_manifest, NULL, bad_path,
        EF_MODEL_IMPORT_SOURCE_ARCHIVE_TAR, (int64_t)now, &report, &record);
    if (status != expected) {
        fprintf(stderr, "bundle case %s expected %d got %d (%s)\n", name, expected, status,
                ef_last_error_message());
        return 0;
    }
    ef_model_record_t looked;
    record_init(&looked);
    if (ef_model_lookup(ctx->registry, "trusted-model", 2, "fp32", &looked) != EF_OK ||
        looked.state != EF_MODEL_STATE_INSTALLED || looked.active != 1) {
        return 0;
    }
    if (dir_count(ctx->staging_dir_path) != 0) return 0;
    return 1;
}

int main(int argc, char** argv) {
    char base[400];
    const char* parent = argc > 1 ? argv[1] : "/tmp";
    snprintf(base, sizeof base, "%s/m2-trust-XXXXXX", parent);
    CHECK(mkdtemp(base) != NULL);

    char path[512];
    snprintf(path, sizeof path, "%s/payload1.bin", base);
    CHECK(write_text(path, kPayload1));
    char payload1_path[512];
    snprintf(payload1_path, sizeof payload1_path, "%s", path);
    snprintf(path, sizeof path, "%s/payload2.bin", base);
    CHECK(write_text(path, kPayload2));
    char payload2_path[512];
    snprintf(payload2_path, sizeof payload2_path, "%s", path);
    snprintf(path, sizeof path, "%s/shared.bin", base);
    CHECK(write_text(path, kPayloadShared));
    char shared_path[512];
    snprintf(shared_path, sizeof shared_path, "%s", path);

    /* 1. Status vocabulary additions. */
    {
        CHECK(strcmp(ef_status_string(EF_UNTRUSTED), "Untrusted") == 0);
        CHECK(strcmp(ef_status_string(EF_ARCHIVE_REJECTED), "Archive rejected") == 0);
        PASS_CASE("status_vocabulary");
    }

    /* 2. Ed25519 RFC 8032 known-answer vector 1 (empty message). */
    {
        static const uint8_t pub[32] = {
            0xd7, 0x5a, 0x98, 0x01, 0x82, 0xb1, 0x0a, 0xb7, 0xd5, 0x4b, 0xfe, 0xd3, 0xc9,
            0x64, 0x07, 0x3a, 0x0e, 0xe1, 0x72, 0xf3, 0xda, 0xa6, 0x23, 0x25, 0xaf, 0x02,
            0x1a, 0x68, 0xf7, 0x07, 0x51, 0x1a};
        static const uint8_t sig[64] = {
            0xe5, 0x56, 0x43, 0x00, 0xc3, 0x60, 0xac, 0x72, 0x90, 0x86, 0xe2, 0xcc, 0x80,
            0x6e, 0x82, 0x8a, 0x84, 0x87, 0x7f, 0x1e, 0xb8, 0xe5, 0xd9, 0x74, 0xd8, 0x73,
            0xe0, 0x65, 0x22, 0x49, 0x01, 0x55, 0x5f, 0xb8, 0x82, 0x15, 0x90, 0xa3, 0x3b,
            0xac, 0xc6, 0x1e, 0x39, 0x70, 0x1c, 0xf9, 0xb4, 0x6b, 0xd2, 0x5b, 0xf5, 0xf0,
            0x59, 0x5b, 0xbe, 0x24, 0x65, 0x51, 0x41, 0x43, 0x8e, 0x7a, 0x10, 0x0b};
        uint32_t valid = 0;
        CHECK(ef_trust_verify_ed25519(pub, NULL, 0, sig, &valid) == EF_OK && valid == 1);
        uint8_t bad[64];
        memcpy(bad, sig, 64);
        bad[0] ^= 1;
        CHECK(ef_trust_verify_ed25519(pub, NULL, 0, bad, &valid) == EF_OK && valid == 0);
        PASS_CASE("ed25519_known_answer");
    }

    /* 3. Manifest digest + canonical signed payload. */
    {
        ManifestHold h1, h2;
        manifest_hold_fixture(&h1, 1);
        manifest_hold_fixture(&h2, 2);
        char digest[EF_MODEL_DIGEST_HEX + 1];
        CHECK(ef_model_manifest_digest(&h1.manifest, digest, sizeof digest) == EF_OK);
        CHECK(strcmp(digest, M2_MANIFEST1_DIGEST) == 0);
        CHECK(ef_model_manifest_digest(&h2.manifest, digest, sizeof digest) == EF_OK);
        CHECK(strcmp(digest, M2_MANIFEST2_DIGEST) == 0);
        SignedHold base;
        signed_hold_init(&base, "BASE_VALID");
        char payload[2048];
        size_t size = 0;
        CHECK(ef_trust_signed_payload(&base.signed_manifest, payload, sizeof payload, &size) ==
              EF_OK);
        CHECK(size > 0 && size < sizeof payload);
        CHECK(strncmp(payload, "edgeflow.signed.manifest.v1\n", 28) == 0);
        char small[8];
        size_t needed = 0;
        CHECK(ef_trust_signed_payload(&base.signed_manifest, small, sizeof small, &needed) ==
              EF_INVALID_ARGUMENT);
        CHECK(needed == size);
        PASS_CASE("manifest_and_signed_payload");
    }

    /* Trust roots for tests. */
    ef_trust_key_t key_a, key_b, key_c, key_a_revoked;
    key_init(&key_a, "acme-models", "key-a", M2_PUBLIC_KEY_A, EF_TRUST_KEY_ACTIVE);
    key_init(&key_b, "acme-models", "key-b", M2_PUBLIC_KEY_B, EF_TRUST_KEY_ACTIVE);
    key_init(&key_c, "other-models", "key-c", M2_PUBLIC_KEY_C, EF_TRUST_KEY_ACTIVE);
    key_init(&key_a_revoked, "acme-models", "key-a", M2_PUBLIC_KEY_A, EF_TRUST_KEY_REVOKED);

    /* 4..9 Signature verdicts. */
    char store_root[512];
    snprintf(store_root, sizeof store_root, "%s/trust-sig", base);
    ef_trust_key_t sig_keys[3] = {key_a, key_b, key_c};
    ef_trust_store_t* sig_store = create_store(store_root, sig_keys, 3, 1, 300);
    CHECK(sig_store != NULL);
    ef_trust_verdict_report_t report;
    CHECK(verify_case(sig_store, "BASE_VALID", 1700000000, &report) == EF_TRUST_VERDICT_TRUSTED);
    CHECK(strcmp(report.reason, "trusted") == 0);
    CHECK(strcmp(report.key_id, "key-a") == 0);
    CHECK(strcmp(report.manifest_digest, M2_MANIFEST1_DIGEST) == 0);
    CHECK(report.valid_signatures == 1 && report.required_signatures == 1);
    PASS_CASE("trust_valid_control");

    {
        SignedHold forged;
        signed_hold_init(&forged, "BASE_VALID");
        forged.signatures[0].signature[9] ^= 0x80;
        verdict_init(&report);
        CHECK(ef_trust_verify_manifest(sig_store, &forged.signed_manifest, 1700000000, &report) ==
              EF_OK);
        CHECK(report.verdict == EF_TRUST_VERDICT_UNTRUSTED);
        PASS_CASE("trust_forged_signature");
    }
    CHECK(verify_case(sig_store, "WRONG_PUBLISHER", 1700000000, &report) ==
          EF_TRUST_VERDICT_UNKNOWN_KEY);
    CHECK(verify_case(sig_store, "UNAUTHORIZED_KEY", 1700000000, &report) ==
          EF_TRUST_VERDICT_UNKNOWN_KEY);
    PASS_CASE("trust_unknown_key");
    CHECK(verify_case(sig_store, "BAD_CANON", 1700000000, &report) == EF_TRUST_VERDICT_UNTRUSTED);
    PASS_CASE("trust_bad_canonicalization");
    {
        SignedHold bad_alg;
        signed_hold_init(&bad_alg, "BASE_VALID");
        bad_alg.signatures[0].algorithm = "rsa2048";
        verdict_init(&report);
        CHECK(ef_trust_verify_manifest(sig_store, &bad_alg.signed_manifest, 1700000000, &report) ==
              EF_OK);
        CHECK(report.verdict == EF_TRUST_VERDICT_UNSUPPORTED_ALGORITHM);
        PASS_CASE("trust_unsupported_algorithm");
    }
    {
        SignedHold malformed;
        signed_hold_init(&malformed, "BASE_VALID");
        malformed.signed_manifest.metadata_version = 0;
        verdict_init(&report);
        CHECK(ef_trust_verify_manifest(sig_store, &malformed.signed_manifest, 1700000000,
                                       &report) == EF_OK);
        CHECK(report.verdict == EF_TRUST_VERDICT_MALFORMED);
        signed_hold_init(&malformed, "BASE_VALID");
        malformed.signed_manifest.signature_count = 0;
        verdict_init(&report);
        CHECK(ef_trust_verify_manifest(sig_store, &malformed.signed_manifest, 1700000000,
                                       &report) == EF_OK);
        CHECK(report.verdict == EF_TRUST_VERDICT_MALFORMED);
        PASS_CASE("trust_malformed_envelope");
    }
    ef_trust_store_destroy(sig_store);

    /* 10. Threshold rules. */
    {
        snprintf(store_root, sizeof store_root, "%s/trust-threshold", base);
        ef_trust_key_t keys[2] = {key_a, key_b};
        ef_trust_store_t* store = create_store(store_root, keys, 2, 2, 300);
        CHECK(store != NULL);
        CHECK(verify_case(store, "V2_VALID", 1700001000, &report) == EF_TRUST_VERDICT_TRUSTED);
        CHECK(report.valid_signatures == 2 && report.required_signatures == 2);
        CHECK(verify_case(store, "BASE_VALID", 1700000000, &report) ==
              EF_TRUST_VERDICT_THRESHOLD_FAILED);
        // Duplicate signature from one key cannot satisfy threshold 2.
        SignedHold dup;
        signed_hold_init(&dup, "V2_VALID");
        dup.signatures[1] = dup.signatures[0];
        verdict_init(&report);
        CHECK(ef_trust_verify_manifest(store, &dup.signed_manifest, 1700001000, &report) == EF_OK);
        CHECK(report.verdict == EF_TRUST_VERDICT_THRESHOLD_FAILED);
        ef_trust_store_destroy(store);
        PASS_CASE("trust_threshold");
    }

    /* 11. Key rotation + revocation. */
    {
        snprintf(store_root, sizeof store_root, "%s/trust-rotate", base);
        ef_trust_store_t* store = create_store(store_root, &key_a, 1, 1, 300);
        CHECK(store != NULL);
        CHECK(verify_case(store, "BASE_VALID", 1700000000, &report) == EF_TRUST_VERDICT_TRUSTED);
        CHECK(ef_trust_store_update_roots(store, &key_b, 1, 1) == EF_OK);
        CHECK(verify_case(store, "BASE_VALID", 1700000100, &report) == EF_TRUST_VERDICT_UNKNOWN_KEY);
        ef_trust_key_t rotated[2] = {key_a_revoked, key_b};
        CHECK(ef_trust_store_update_roots(store, rotated, 2, 1) == EF_OK);
        CHECK(verify_case(store, "BASE_VALID", 1700000100, &report) == EF_TRUST_VERDICT_REVOKED);
        {
            ef_trust_verdict_t got = verify_case(store, "V2_B_SIGNED", 1700001000, &report);
            if (got != EF_TRUST_VERDICT_TRUSTED) {
                fprintf(stderr, "V2_B_SIGNED verdict=%d reason=%s valid=%u req=%u\n", got,
                        report.reason, report.valid_signatures, report.required_signatures);
            }
            CHECK(got == EF_TRUST_VERDICT_TRUSTED);
        }
        CHECK(strcmp(report.key_id, "key-b") == 0);
        ef_trust_key_t bad_alg = key_a;
        bad_alg.algorithm = "ed448";
        CHECK(ef_trust_store_update_roots(store, &bad_alg, 1, 1) == EF_NOT_SUPPORTED);
        CHECK(ef_trust_store_update_roots(store, &key_a, 1, 0) == EF_INVALID_ARGUMENT);
        ef_trust_store_destroy(store);
        PASS_CASE("trust_rotation_revocation");
    }

    /* 12. Expiry / not-yet-valid boundaries. */
    {
        snprintf(store_root, sizeof store_root, "%s/trust-boundary", base);
        ef_trust_store_t* store = create_store(store_root, &key_a, 1, 1, 300);
        CHECK(store != NULL);
        CHECK(verify_case(store, "BASE_VALID", 1700086400, &report) == EF_TRUST_VERDICT_TRUSTED);
        ef_trust_store_destroy(store);
        snprintf(store_root, sizeof store_root, "%s/trust-expired", base);
        store = create_store(store_root, &key_a, 1, 1, 300);
        CHECK(store != NULL);
        CHECK(verify_case(store, "BASE_VALID", 1700086401, &report) == EF_TRUST_VERDICT_EXPIRED);
        ef_trust_store_destroy(store);
        snprintf(store_root, sizeof store_root, "%s/trust-future", base);
        store = create_store(store_root, &key_a, 1, 1, 300);
        CHECK(store != NULL);
        CHECK(verify_case(store, "FUTURE", 1700000500, &report) ==
              EF_TRUST_VERDICT_NOT_YET_VALID);
        ef_trust_store_destroy(store);
        PASS_CASE("trust_expiry_boundaries");
    }

    /* 13. replay / conflict / rollback epoch floor. */
    {
        snprintf(store_root, sizeof store_root, "%s/trust-replay", base);
        ef_trust_key_t replay_keys[2] = {key_a, key_b};
        ef_trust_store_t* store = create_store(store_root, replay_keys, 2, 1, 300);
        CHECK(store != NULL);
        CHECK(verify_case(store, "BASE_VALID", 1700000000, &report) == EF_TRUST_VERDICT_TRUSTED);
        CHECK(verify_case(store, "ALT_V1_MANIFEST2", 1700000000, &report) ==
              EF_TRUST_VERDICT_CONFLICT);
        CHECK(verify_case(store, "BASE_VALID", 1700000000, &report) == EF_TRUST_VERDICT_TRUSTED);
        CHECK(verify_case(store, "V2_B_SIGNED", 1700001000, &report) == EF_TRUST_VERDICT_TRUSTED);
        CHECK(verify_case(store, "BASE_VALID", 1700001100, &report) == EF_TRUST_VERDICT_REPLAY);
        CHECK(verify_case(store, "V2_B_SIGNED", 1700001200, &report) == EF_TRUST_VERDICT_TRUSTED);
        CHECK(verify_case(store, "LOW_EPOCH", 1700002000, &report) ==
              EF_TRUST_VERDICT_ROLLBACK_REJECTED);
        CHECK(verify_case(store, "EXPIRED", 1700002000, &report) == EF_TRUST_VERDICT_EXPIRED);
        ef_trust_store_destroy(store);
        PASS_CASE("trust_replay_conflict_rollback");
    }

    /* 14. Clock rollback guard + durable floors across reopen. */
    {
        snprintf(store_root, sizeof store_root, "%s/trust-clock", base);
        ef_trust_store_t* store = create_store(store_root, &key_a, 1, 1, 300);
        CHECK(store != NULL);
        CHECK(verify_case(store, "CLOCK_NEW", 1700002000, &report) == EF_TRUST_VERDICT_TRUSTED);
        CHECK(verify_case(store, "CLOCK_NEXT", 1700000500, &report) ==
              EF_TRUST_VERDICT_CLOCK_ROLLBACK);
        ef_trust_store_destroy(store);
        store = create_store(store_root, &key_a, 1, 1, 300);
        CHECK(store != NULL);
        ef_trust_state_t state;
        memset(&state, 0, sizeof state);
        state.struct_size = sizeof state;
        state.struct_version = EF_TRUST_STATE_VERSION;
        CHECK(ef_trust_store_get_state(store, "acme-models", &state) == EF_OK);
        CHECK(state.metadata_version == 6 && state.rollback_epoch == 6);
        CHECK(state.last_observed_time == 1700002000);
        CHECK(verify_case(store, "BASE_VALID", 1700000500, &report) == EF_TRUST_VERDICT_REPLAY);
        PASS_CASE("trust_clock_rollback_and_durability");
        ef_trust_store_destroy(store);
    }

    /* 15. Corrupt trust state fails closed; explicit recovery reset. */
    {
        snprintf(store_root, sizeof store_root, "%s/trust-corrupt", base);
        ef_trust_store_t* store = create_store(store_root, &key_a, 1, 1, 300);
        CHECK(store != NULL);
        ef_trust_store_destroy(store);
        char state_path[512];
        snprintf(state_path, sizeof state_path, "%s/trust.meta", store_root);
        CHECK(write_text(state_path, "corrupted trust metadata\n"));
        store = create_store(store_root, &key_a, 1, 1, 300);
        CHECK(store != NULL);
        CHECK(verify_case(store, "BASE_VALID", 1700000000, &report) ==
              EF_TRUST_VERDICT_POLICY_REJECTED);
        CHECK(ef_trust_store_reset_state(store, 0, NULL, NULL) == EF_INVALID_ARGUMENT);
        uint64_t prev_mv = 0, prev_epoch = 0;
        CHECK(ef_trust_store_reset_state(store, EF_TRUST_RESET_APPROVED, &prev_mv, &prev_epoch) ==
              EF_OK);
        CHECK(verify_case(store, "BASE_VALID", 1700000000, &report) == EF_TRUST_VERDICT_TRUSTED);
        ef_trust_store_destroy(store);
        PASS_CASE("trust_corrupt_state_recovery");
    }

    /* 16. Integrity verification (tamper/truncate/extra/known-answer). */
    {
        ef_integrity_result_t result;
        memset(&result, 0, sizeof result);
        result.struct_size = sizeof result;
        result.struct_version = EF_INTEGRITY_RESULT_VERSION;
        CHECK(ef_integrity_verify_file(shared_path, strlen(kPayloadShared), M2_ARTIFACT1_SHA,
                                       &result) == EF_OK);
        CHECK(result.verified == 1);
        char tamper_path[512];
        snprintf(tamper_path, sizeof tamper_path, "%s/tamper.bin", base);
        char tampered[64];
        snprintf(tampered, sizeof tampered, "%s", kPayloadShared);
        tampered[4] ^= 1;
        CHECK(write_text(tamper_path, tampered));
        CHECK(ef_integrity_verify_file(tamper_path, strlen(kPayloadShared), M2_ARTIFACT1_SHA,
                                       &result) == EF_OK);
        CHECK(result.verified == 0 && result.actual_size == strlen(kPayloadShared));
        CHECK(strcmp(result.actual_sha256, M2_ARTIFACT1_SHA) != 0);
        char extra[64];
        snprintf(extra, sizeof extra, "%sx", kPayloadShared);
        CHECK(write_text(tamper_path, extra));
        CHECK(ef_integrity_verify_file(tamper_path, strlen(kPayloadShared), M2_ARTIFACT1_SHA,
                                       &result) == EF_OK);
        CHECK(result.verified == 0 && result.actual_size == strlen(kPayloadShared) + 1);
        CHECK(ef_integrity_verify_file(payload1_path, strlen(kPayload1), M2_ARTIFACT1_SHA,
                                       &result) == EF_OK && result.verified == 0);
        char missing[512];
        snprintf(missing, sizeof missing, "%s/nope.bin", base);
        CHECK(ef_integrity_verify_file(missing, 1, M2_ARTIFACT1_SHA, &result) == EF_NOT_FOUND);
        PASS_CASE("integrity_streaming_exact_size_digest");
    }

    /* 17..27 Signed import-to-install pipeline + archive hardening. */
    {
        char registry_root[512];
        snprintf(registry_root, sizeof registry_root, "%s/registry", base);
        ef_model_registry_config_t registry_config = {
            sizeof registry_config, EF_MODEL_REGISTRY_CONFIG_VERSION, registry_root, 0, 0};
        ef_model_registry_t* registry = NULL;
        CHECK(ef_model_registry_create(&registry_config, &registry) == EF_OK);
        snprintf(store_root, sizeof store_root, "%s/trust-pipeline", base);
        ef_trust_key_t pipeline_keys[2] = {key_a, key_b};
        ef_trust_store_t* trust = create_store(store_root, pipeline_keys, 2, 1, 300);
        CHECK(trust != NULL);

        SignedHold base_signed, forged, expired, v2;
        signed_hold_init(&base_signed, "BASE_VALID");
        signed_hold_init(&forged, "BASE_VALID");
        forged.signatures[0].signature[3] ^= 0x10;
        signed_hold_init(&expired, "EXPIRED");
        signed_hold_init(&v2, "V2_VALID");

        ef_model_record_t record;
        record_init(&record);
        verdict_init(&report);
        CHECK(ef_model_import_signed(registry, trust, &base_signed.signed_manifest, NULL, shared_path, 0,
                                     1700000000, &report, &record) == EF_OK);
        CHECK(report.verdict == EF_TRUST_VERDICT_TRUSTED);
        CHECK(record.state == EF_MODEL_STATE_INSTALLED && record.version == 1);
        uint64_t generation = 0;
        CHECK(ef_model_activate(registry, "trusted-model", 1, "fp32", 0, &generation) == EF_OK);
        CHECK(generation == 1);
        PASS_CASE("signed_import_valid_control");

        // Trust failure happens before source access: missing path still returns EF_UNTRUSTED.
        char missing_source[512];
        snprintf(missing_source, sizeof missing_source, "%s/does-not-exist.pte", base);
        record_init(&record);
        verdict_init(&report);
        CHECK(ef_model_import_signed(registry, trust, &forged.signed_manifest, NULL,
                                     missing_source, 0, 1700000000, &report, &record) ==
              EF_UNTRUSTED);
        CHECK(report.verdict == EF_TRUST_VERDICT_UNTRUSTED);
        record_init(&record);
        verdict_init(&report);
        CHECK(ef_model_import_signed(registry, trust, &expired.signed_manifest, NULL,
                                     missing_source, 0, 1700000200, &report, &record) ==
              EF_UNTRUSTED);
        CHECK(report.verdict == EF_TRUST_VERDICT_EXPIRED);
        PASS_CASE("pipeline_order_trust_before_parser_source");

        // Valid signature, tampered bytes: integrity mismatch, v1 remains active.
        char tampered_path[512];
        snprintf(tampered_path, sizeof tampered_path, "%s/pipeline_tampered.bin", base);
        char tampered_shared[64];
        snprintf(tampered_shared, sizeof tampered_shared, "%s", kPayloadShared);
        tampered_shared[2] ^= 0x02;
        CHECK(write_text(tampered_path, tampered_shared));
        record_init(&record);
        verdict_init(&report);
        CHECK(ef_model_import_signed(registry, trust, &base_signed.signed_manifest, NULL, tampered_path,
                                     0, 1700000100, &report, &record) == EF_INTEGRITY);
        CHECK(report.verdict == EF_TRUST_VERDICT_TRUSTED);
        record_init(&record);
        CHECK(ef_model_lookup(registry, "trusted-model", 1, "fp32", &record) == EF_OK);
        CHECK(record.state == EF_MODEL_STATE_INSTALLED && record.active == 1 &&
              record.active_generation == 1);
        PASS_CASE("signed_import_digest_mismatch_preserves_active");

        // Compatibility precheck rejection before archive extraction.
        ef_capability_snapshot_t snapshot;
        memset(&snapshot, 0, sizeof snapshot);
        snapshot.struct_size = sizeof snapshot;
        snapshot.struct_version = EF_MODEL_CAPABILITY_SNAPSHOT_VERSION;
        snapshot.runtime_id = "executorch";
        snapshot.runtime_abi_version = 1;
        snapshot.runtime_major = 1;
        snapshot.runtime_minor = 5;
        snapshot.runtime_patch = 0;
        snapshot.source = "m2-gate-snapshot";
        snapshot.confidence = 95;
        static const char* fmt_onxx[] = {"onnx"};
        snapshot.supported_formats[0] = fmt_onxx[0];
        snapshot.supported_format_count = 1;
        static const char* prec_fp32[] = {"fp32"};
        snapshot.supported_precisions[0] = prec_fp32[0];
        snapshot.supported_precision_count = 1;
        static const char* op_conv[] = {"aten::conv2d"};
        snapshot.supported_ops[0] = op_conv[0];
        snapshot.supported_op_count = 1;
        for (uint32_t i = 0; i < EF_MODEL_CAPABILITY_COUNT; ++i) {
            snapshot.capability_state[i] = EF_CAPABILITY_UNSUPPORTED;
        }
        snapshot.capability_state[0] = EF_CAPABILITY_SUPPORTED;
        record_init(&record);
        verdict_init(&report);
        CHECK(ef_model_import_signed(registry, trust, &base_signed.signed_manifest, &snapshot,
                                     shared_path, 0, 1700000100, &report, &record) ==
              EF_NOT_SUPPORTED);
        PASS_CASE("signed_import_compat_before_extraction");

        // Valid signed TAR bundle installs model version 2.
        TarBuf tar = {0};
        tar_append(&tar, M2_ARTIFACT_PATH, kPayload2, strlen(kPayload2), '0', 0, 0);
        tar_finish(&tar);
        char bundle_path[512];
        snprintf(bundle_path, sizeof bundle_path, "%s/valid_v2.tar", base);
        CHECK(write_tar_file(bundle_path, &tar));
        free(tar.data);
        tar.data = NULL;
        record_init(&record);
        verdict_init(&report);
        CHECK(ef_model_import_signed(registry, trust, &v2.signed_manifest, NULL, bundle_path,
                                     EF_MODEL_IMPORT_SOURCE_ARCHIVE_TAR, 1700002000, &report,
                                     &record) == EF_OK);
        CHECK(record.state == EF_MODEL_STATE_INSTALLED && record.version == 2);
        CHECK(ef_model_activate(registry, "trusted-model", 2, "fp32", 0, &generation) == EF_OK);
        CHECK(generation == 2);
        char staging_dir_path[512];
        snprintf(staging_dir_path, sizeof staging_dir_path, "%s/staging", registry_root);
        CHECK(dir_count(staging_dir_path) == 0);
        PASS_CASE("signed_bundle_valid_control");

        // Operational rollback to still-installed v1 works while trust epoch stays 2.
        CHECK(ef_model_rollback(registry, "trusted-model", 1, "fp32", 0, &generation) == EF_OK);
        CHECK(ef_model_activate(registry, "trusted-model", 2, "fp32", 0, &generation) == EF_OK);
        ef_trust_state_t trust_state;
        memset(&trust_state, 0, sizeof trust_state);
        trust_state.struct_size = sizeof trust_state;
        trust_state.struct_version = EF_TRUST_STATE_VERSION;
        CHECK(ef_trust_store_get_state(trust, "acme-models", &trust_state) == EF_OK);
        CHECK(trust_state.rollback_epoch == 2);
        PASS_CASE("operational_rollback_separate_from_trust_epoch");

        BundleCtx bundle_ctx;
        bundle_ctx.registry = registry;
        bundle_ctx.trust = trust;
        bundle_ctx.v2 = &v2;
        bundle_ctx.base = base;
        bundle_ctx.staging_dir_path = staging_dir_path;

        /* 22. Path traversal archive. */
        {
            TarBuf bad = {0};
            tar_append(&bad, "../evil.pte", kPayload2, strlen(kPayload2), '0', 0, 0);
            tar_finish(&bad);
            CHECK(expect_bundle_rejected(&bundle_ctx, "traversal", &bad, EF_ARCHIVE_REJECTED, 1700002000));
            free(bad.data);
            PASS_CASE("bundle_traversal_rejected");
        }
        /* 23. Link entry rejected. */
        {
            TarBuf bad = {0};
            tar_append(&bad, M2_ARTIFACT_PATH, kPayload2, strlen(kPayload2), '2', 0, 0);
            tar_finish(&bad);
            CHECK(expect_bundle_rejected(&bundle_ctx, "symlink", &bad, EF_ARCHIVE_REJECTED, 1700002000));
            free(bad.data);
            PASS_CASE("bundle_link_rejected");
        }
        /* 24. Duplicate path rejected. */
        {
            TarBuf bad = {0};
            tar_append(&bad, M2_ARTIFACT_PATH, kPayload2, strlen(kPayload2), '0', 0, 0);
            tar_append(&bad, M2_ARTIFACT_PATH, kPayload2, strlen(kPayload2), '0', 0, 0);
            tar_finish(&bad);
            CHECK(expect_bundle_rejected(&bundle_ctx, "duplicate", &bad, EF_ARCHIVE_REJECTED, 1700002000));
            free(bad.data);
            PASS_CASE("bundle_duplicate_rejected");
        }
        /* 25. Oversized declared entry rejected preflight. */
        {
            TarBuf bad = {0};
            tar_append(&bad, M2_ARTIFACT_PATH, "", 0, '0',
                       EF_BUNDLE_MAX_ENTRY_BYTES + 1, 0);
            tar_finish(&bad);
            CHECK(expect_bundle_rejected(&bundle_ctx, "oversize", &bad, EF_ARCHIVE_REJECTED, 1700002000));
            free(bad.data);
            PASS_CASE("bundle_oversize_rejected");
        }
        /* 26. Malformed header / truncated archive rejected. */
        {
            TarBuf bad = {0};
            tar_append(&bad, M2_ARTIFACT_PATH, kPayload2, strlen(kPayload2), '0', 0, 1);
            tar_finish(&bad);
            CHECK(expect_bundle_rejected(&bundle_ctx, "malformed", &bad, EF_ARCHIVE_REJECTED, 1700002000));
            free(bad.data);
            TarBuf trunc = {0};
            tar_append(&trunc, M2_ARTIFACT_PATH, kPayload2, strlen(kPayload2), '0', 0, 0);
            tar_finish(&trunc);
            trunc.len = 512 + 10; /* header declares 25 bytes; archive cut mid-data */
            CHECK(expect_bundle_rejected(&bundle_ctx, "truncated", &trunc, EF_ARCHIVE_REJECTED, 1700002000));
            free(trunc.data);
            PASS_CASE("bundle_malformed_truncated_rejected");
        }
        /* 27. Inventory mismatch + digest mismatch same size. */
        {
            TarBuf extra = {0};
            tar_append(&extra, M2_ARTIFACT_PATH, kPayload2, strlen(kPayload2), '0', 0, 0);
            tar_append(&extra, "extra.bin", "extra", 5, '0', 0, 0);
            tar_finish(&extra);
            CHECK(expect_bundle_rejected(&bundle_ctx, "extra_entry", &extra, EF_ARCHIVE_REJECTED, 1700002000));
            free(extra.data);
            char wrong[64];
            snprintf(wrong, sizeof wrong, "%s", kPayload2);
            wrong[1] ^= 0x01;
            TarBuf bad_digest = {0};
            tar_append(&bad_digest, M2_ARTIFACT_PATH, wrong, strlen(wrong), '0', 0, 0);
            tar_finish(&bad_digest);
            CHECK(expect_bundle_rejected(&bundle_ctx, "wrong_content", &bad_digest, EF_INTEGRITY, 1700002000));
            free(bad_digest.data);
            PASS_CASE("bundle_inventory_and_digest_rejected");
        }

        /* 28. Identity-bound resume rejection (M1 transfer contract). */
        {
            ManifestHold resume_manifest;
            manifest_hold_init(&resume_manifest, "resume-model", 1, M2_ARTIFACT_PATH,
                               M2_ARTIFACT2_SHA, M2_ARTIFACT2_SIZE);
            ef_model_transfer_t* transfer = NULL;
            record_init(&record);
            CHECK(ef_model_transfer_begin(registry, &resume_manifest.manifest, &transfer,
                                          &record) == EF_OK);
            CHECK(ef_model_transfer_progress(registry, transfer, 5, M2_ARTIFACT2_SIZE) == EF_OK);
            record_init(&record);
            CHECK(ef_model_transfer_complete(registry, transfer, payload1_path, &record) ==
                  EF_INTEGRITY);
            ef_model_transfer_release(transfer);
            record_init(&record);
            CHECK(ef_model_lookup(registry, "resume-model", 1, "fp32", &record) == EF_OK);
            CHECK(record.state == EF_MODEL_STATE_FAILED);
            ef_model_transfer_t* retry = NULL;
            record_init(&record);
            CHECK(ef_model_transfer_begin(registry, &resume_manifest.manifest, &retry, &record) ==
                  EF_OK);
            CHECK(ef_model_transfer_progress(registry, retry, M2_ARTIFACT2_SIZE - 3,
                                             M2_ARTIFACT2_SIZE) == EF_OK);
            record_init(&record);
            CHECK(ef_model_transfer_complete(registry, retry, payload2_path, &record) == EF_OK);
            CHECK(record.state == EF_MODEL_STATE_INSTALLED);
            ef_model_transfer_release(retry);
            PASS_CASE("resume_identity_binding");
        }

        /* 29. Multi-artifact install is rejected before any commit. */
        {
            ManifestHold multi;
            manifest_hold_init(&multi, "multi-model", 1, M2_ARTIFACT_PATH, M2_ARTIFACT2_SHA,
                               M2_ARTIFACT2_SIZE);
            ef_model_artifact_t extra_artifact = multi.artifact;
            extra_artifact.path = "extra.bin";
            extra_artifact.size_bytes = strlen(kPayloadShared);
            memcpy(extra_artifact.sha256, M2_ARTIFACT1_SHA, EF_MODEL_DIGEST_HEX + 1);
            ef_model_artifact_t artifacts[2] = {multi.artifact, extra_artifact};
            multi.manifest.artifacts = artifacts;
            multi.manifest.artifact_count = 2;
            record_init(&record);
            CHECK(ef_model_import_file(registry, &multi.manifest, NULL, payload2_path, &record) ==
                  EF_NOT_SUPPORTED);
            ef_model_record_t looked;
            record_init(&looked);
            CHECK(ef_model_lookup(registry, "multi-model", 1, "fp32", &looked) == EF_OK);
            CHECK(looked.state == EF_MODEL_STATE_FAILED);
            CHECK(ef_model_import_signed(registry, trust, &v2.signed_manifest, NULL,
                                         missing_source, EF_MODEL_IMPORT_SOURCE_ARCHIVE_TAR,
                                         1700002000, &report, &record) == EF_NOT_FOUND);
            PASS_CASE("multi_artifact_rejected");
        }

        ef_trust_store_destroy(trust);
        ef_model_registry_destroy(registry);
        PASS_CASE("signed_import_active_preserved_after_attacks");
    }

    printf("M2 ABI OK: trust, integrity, archive hardening and signed import pipeline passed\n");
    return 0;
}
