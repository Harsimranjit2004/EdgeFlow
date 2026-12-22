// EdgeFlow iOS React Native module: M1 model lifecycle, M2 trust & integrity,
// M3 runtime resolution/capabilities over the approved public C ABI.
//
// JSON text crosses the bridge (plain strings) and this module converts to/from the
// frozen C structs using EdgeFlowBridge.h. Handles are opaque numeric tokens from the
// core handle registry. Long filesystem/registry work runs on the module's method
// queue (never the JS thread). Errors follow the EdgeFlowModule convention:
// reject(code=<decimal status>, message="<status text>: <last error message>").
#import <Foundation/Foundation.h>
#import <React/RCTBridgeModule.h>

#include <edgeflow/edgeflow.h>
#include "adapter/executorch/register_builtin.h"
#include "EdgeFlowBridge.h"

// Builtin runtime-adapter provider registration lives in the linked runtime archive
// (register_runtime.cpp, included in the package with the M3 symbols). The internal
// header is not shipped in the package include set, so declare the entry point here.
namespace edgeflow::adapter::executorch {
void register_builtin_runtime_provider();
}

#include <cstring>
#include <memory>
#include <string>

namespace {

using edgeflow::rnbridge::Json;
using edgeflow::rnbridge::ParsedManifest;
using edgeflow::rnbridge::ParsedResolution;
using edgeflow::rnbridge::ParsedRuntimeCapabilities;
using edgeflow::rnbridge::ParsedSignedManifest;
using edgeflow::rnbridge::ParsedSnapshot;
using edgeflow::rnbridge::ParsedTrustKeys;

NSString *StatusText(ef_status_t status) {
  const char *text = ef_status_string(status);
  return text != nullptr ? [NSString stringWithUTF8String:text] : @"unknown";
}

NSString *LastMessage() {
  const char *message = ef_last_error_message();
  return (message != nullptr && message[0] != '\0') ? [NSString stringWithUTF8String:message] : @"";
}

void RejectStatus(RCTPromiseRejectBlock reject, ef_status_t status) {
  NSString *code = [NSString stringWithFormat:@"%d", (int)status];
  NSString *last = LastMessage();
  NSString *text = last.length > 0
      ? [NSString stringWithFormat:@"%@: %@", StatusText(status), last]
      : [NSString stringWithFormat:@"%@", StatusText(status)];
  reject(code, text, nil);
}

void RejectException(RCTPromiseRejectBlock reject, const char *what) {
  NSString *message = what != nullptr ? [NSString stringWithUTF8String:what] : @"bridge error";
  reject(@"1", message, nil);
}

void EnsureRuntime() {
  static dispatch_once_t once;
  dispatch_once(&once, ^{
    edgeflow::adapter::executorch::register_builtin_resolver();
    edgeflow::adapter::executorch::register_builtin_runtime_provider();
  });
}

template <typename T>
T *HandleFrom(double value) {
  return reinterpret_cast<T *>(static_cast<intptr_t>(static_cast<int64_t>(value)));
}

double HandleTo(const void *pointer) {
  return static_cast<double>(static_cast<int64_t>(reinterpret_cast<intptr_t>(pointer)));
}

std::string ToStd(NSString *text) {
  return text != nil ? std::string(text.UTF8String) : std::string();
}

NSDictionary *ParseVerdict(const Json &verdictJson, ef_trust_verdict_report_t *out) {
  std::memset(out, 0, sizeof *out);
  out->struct_size = sizeof *out;
  out->struct_version = EF_TRUST_VERDICT_VERSION;
  out->verdict = static_cast<ef_trust_verdict_t>(verdictJson.i64("verdict", 0));
  edgeflow::rnbridge::copyFixed(out->publisher_id, sizeof out->publisher_id, verdictJson.str("publisherId", ""));
  edgeflow::rnbridge::copyFixed(out->key_id, sizeof out->key_id, verdictJson.str("keyId", ""));
  edgeflow::rnbridge::copyFixed(out->manifest_digest, sizeof out->manifest_digest, verdictJson.str("manifestDigest", ""));
  edgeflow::rnbridge::copyFixed(out->metadata_digest, sizeof out->metadata_digest, verdictJson.str("metadataDigest", ""));
  out->metadata_version = verdictJson.u64("metadataVersion", 0);
  out->rollback_epoch = verdictJson.u64("rollbackEpoch", 0);
  out->issued_at_unix = verdictJson.i64("issuedAt", 0);
  out->expires_at_unix = verdictJson.i64("expiresAt", 0);
  out->valid_signatures = verdictJson.u32("validSignatures", 0);
  out->required_signatures = verdictJson.u32("requiredSignatures", 0);
  edgeflow::rnbridge::copyFixed(out->reason, sizeof out->reason, verdictJson.str("reason", ""));
  return @{};
}

std::unique_ptr<ParsedSnapshot> ParseOptionalSnapshot(NSString *snapshotJson) {
  if (snapshotJson == nil || [snapshotJson isKindOfClass:[NSNull class]] || snapshotJson.length == 0) return nullptr;
  return std::make_unique<ParsedSnapshot>(Json::parse(ToStd(snapshotJson)));
}

std::unique_ptr<ParsedRuntimeCapabilities> ParseOptionalRuntimeCaps(NSString *capsJson) {
  if (capsJson == nil || [capsJson isKindOfClass:[NSNull class]] || capsJson.length == 0) return nullptr;
  return std::make_unique<ParsedRuntimeCapabilities>(Json::parse(ToStd(capsJson)));
}

}  // namespace

@interface EdgeFlowModelModule : NSObject <RCTBridgeModule>
@end

@implementation EdgeFlowModelModule

RCT_EXPORT_MODULE(EdgeFlowModel)

+ (BOOL)requiresMainQueueSetup {
  return NO;
}

- (dispatch_queue_t)methodQueue {
  return dispatch_queue_create("dev.edgeflow.model", DISPATCH_QUEUE_SERIAL);
}

// ---------------------------------------------------------------------------
// M1 — model lifecycle
// ---------------------------------------------------------------------------

RCT_EXPORT_METHOD(modelManifestDigest:(NSString *)manifestJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    std::unique_ptr<ParsedManifest> manifest;
    manifest.reset(new ParsedManifest(Json::parse(ToStd(manifestJson))));
    char digest[EF_MODEL_DIGEST_HEX + 1] = {0};
    const ef_status_t status = ef_model_manifest_digest(manifest->get(), digest, sizeof digest);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve([NSString stringWithUTF8String:digest]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(modelRegistryCreate:(NSString *)storageRoot
                  quotaBytes:(double)quotaBytes
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_model_registry_config_t config;
    std::memset(&config, 0, sizeof config);
    config.struct_size = sizeof config;
    config.struct_version = EF_MODEL_REGISTRY_CONFIG_VERSION;
    const std::string root = ToStd(storageRoot);
    config.storage_root = root.c_str();
    config.cache_quota_bytes = quotaBytes > 0 ? (uint64_t)quotaBytes : 0;
    ef_model_registry_t *registry = nullptr;
    const ef_status_t status = ef_model_registry_create(&config, &registry);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve(@(HandleTo(registry)));
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(modelRegistryDestroy:(double)registry
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  ef_model_registry_destroy(HandleFrom<ef_model_registry_t>(registry));
  resolve(nil);
}

RCT_EXPORT_METHOD(modelRegister:(double)registry
                  manifestJson:(NSString *)manifestJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    std::unique_ptr<ParsedManifest> manifest(new ParsedManifest(Json::parse(ToStd(manifestJson))));
    ef_model_record_t record;
    std::memset(&record, 0, sizeof record);
    record.struct_size = sizeof record;
    record.struct_version = EF_MODEL_RECORD_VERSION;
    const ef_status_t status = ef_model_register(HandleFrom<ef_model_registry_t>(registry), manifest->get(), &record);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve([NSString stringWithUTF8String:edgeflow::rnbridge::recordJson(record).dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(modelCatalogDiscover:(double)registry
                  manifestJson:(NSString *)manifestJson
                  sourceRef:(NSString *)sourceRef
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    std::unique_ptr<ParsedManifest> manifest(new ParsedManifest(Json::parse(ToStd(manifestJson))));
    ef_model_record_t record;
    std::memset(&record, 0, sizeof record);
    record.struct_size = sizeof record;
    record.struct_version = EF_MODEL_RECORD_VERSION;
    const std::string source = ToStd(sourceRef);
    const ef_status_t status = ef_model_catalog_discover(
        HandleFrom<ef_model_registry_t>(registry), manifest->get(), source.c_str(), &record);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve([NSString stringWithUTF8String:edgeflow::rnbridge::recordJson(record).dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(modelLookup:(double)registry
                  modelId:(NSString *)modelId
                  version:(double)version
                  variant:(NSString *)variant
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_model_record_t record;
    std::memset(&record, 0, sizeof record);
    record.struct_size = sizeof record;
    record.struct_version = EF_MODEL_RECORD_VERSION;
    const std::string id = ToStd(modelId);
    const std::string var = ToStd(variant);
    const ef_status_t status = ef_model_lookup(
        HandleFrom<ef_model_registry_t>(registry), id.c_str(), (int64_t)version, var.c_str(), &record);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve([NSString stringWithUTF8String:edgeflow::rnbridge::recordJson(record).dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(modelList:(double)registry
                  includeRemoteOnly:(BOOL)includeRemoteOnly
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_model_registry_t *reg = HandleFrom<ef_model_registry_t>(registry);
    const uint32_t flags = includeRemoteOnly ? EF_MODEL_LIST_INCLUDE_REMOTE_ONLY : 0;
    size_t total = 0;
    ef_model_record_t *records = nullptr;
    size_t capacity = 0;
    ef_status_t status = ef_model_list(reg, flags, 0, records, capacity, &total);
    std::vector<ef_model_record_t> storage;
    if (total > 0) {
      storage.resize(total);
      for (auto &entry : storage) {
        std::memset(&entry, 0, sizeof entry);
        entry.struct_size = sizeof entry;
        entry.struct_version = EF_MODEL_RECORD_VERSION;
      }
      records = storage.data();
      capacity = storage.size();
      status = ef_model_list(reg, flags, 0, records, capacity, &total);
    }
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    Json out = Json::object();
    Json list = Json::array();
    const size_t count = std::min<size_t>(total, storage.size());
    for (size_t i = 0; i < count; ++i) list.push(edgeflow::rnbridge::recordJson(storage[i]));
    out.set("records", list);
    out.set("total", Json(static_cast<int64_t>(total)));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(modelImportFile:(double)registry
                  manifestJson:(NSString *)manifestJson
                  snapshotJson:(NSString *)snapshotJson
                  sourcePath:(NSString *)sourcePath
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    std::unique_ptr<ParsedManifest> manifest(new ParsedManifest(Json::parse(ToStd(manifestJson))));
    std::unique_ptr<ParsedSnapshot> snapshot = ParseOptionalSnapshot(snapshotJson);
    ef_model_record_t record;
    std::memset(&record, 0, sizeof record);
    record.struct_size = sizeof record;
    record.struct_version = EF_MODEL_RECORD_VERSION;
    const std::string path = ToStd(sourcePath);
    const ef_status_t status = ef_model_import_file(
        HandleFrom<ef_model_registry_t>(registry), manifest->get(),
        snapshot ? snapshot->get() : nullptr, path.c_str(), &record);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve([NSString stringWithUTF8String:edgeflow::rnbridge::recordJson(record).dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(modelActivate:(double)registry
                  modelId:(NSString *)modelId
                  version:(double)version
                  variant:(NSString *)variant
                  expectedGeneration:(double)expectedGeneration
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const std::string id = ToStd(modelId);
    const std::string var = ToStd(variant);
    uint64_t generation = 0;
    const ef_status_t status = ef_model_activate(
        HandleFrom<ef_model_registry_t>(registry), id.c_str(), (int64_t)version, var.c_str(),
        expectedGeneration > 0 ? (uint64_t)expectedGeneration : 0, &generation);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve(@((double)generation));
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(modelAcquireLease:(double)registry
                  modelId:(NSString *)modelId
                  version:(double)version
                  variant:(NSString *)variant
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const std::string id = ToStd(modelId);
    const std::string var = ToStd(variant);
    ef_model_lease_t *lease = nullptr;
    ef_model_record_t record;
    std::memset(&record, 0, sizeof record);
    record.struct_size = sizeof record;
    record.struct_version = EF_MODEL_RECORD_VERSION;
    const ef_status_t status = ef_model_acquire_lease(
        HandleFrom<ef_model_registry_t>(registry), id.c_str(), (int64_t)version, var.c_str(), &lease, &record);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    Json out = Json::object();
    out.set("lease", Json(HandleTo(lease)));
    out.set("record", edgeflow::rnbridge::recordJson(record));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(modelLeaseRelease:(double)lease
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  ef_model_lease_release(HandleFrom<ef_model_lease_t>(lease));
  resolve(nil);
}

RCT_EXPORT_METHOD(modelRollback:(double)registry
                  modelId:(NSString *)modelId
                  targetVersion:(double)targetVersion
                  variant:(NSString *)variant
                  expectedGeneration:(double)expectedGeneration
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const std::string id = ToStd(modelId);
    const std::string var = ToStd(variant);
    uint64_t generation = 0;
    const ef_status_t status = ef_model_rollback(
        HandleFrom<ef_model_registry_t>(registry), id.c_str(), (int64_t)targetVersion, var.c_str(),
        expectedGeneration > 0 ? (uint64_t)expectedGeneration : 0, &generation);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve(@((double)generation));
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(modelRemove:(double)registry
                  modelId:(NSString *)modelId
                  version:(double)version
                  variant:(NSString *)variant
                  allowDeactivate:(BOOL)allowDeactivate
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const std::string id = ToStd(modelId);
    const std::string var = ToStd(variant);
    const ef_status_t status = ef_model_remove(
        HandleFrom<ef_model_registry_t>(registry), id.c_str(), (int64_t)version, var.c_str(),
        allowDeactivate ? EF_MODEL_REMOVE_ALLOW_DEACTIVATE : 0);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve(nil);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(modelCacheStats:(double)registry
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_model_cache_stats_t stats;
    std::memset(&stats, 0, sizeof stats);
    stats.struct_size = sizeof stats;
    stats.struct_version = EF_MODEL_CACHE_STATS_VERSION;
    const ef_status_t status = ef_model_cache_stats(HandleFrom<ef_model_registry_t>(registry), &stats);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve([NSString stringWithUTF8String:edgeflow::rnbridge::cacheStatsJson(stats).dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(modelCacheSetQuota:(double)registry
                  quotaBytes:(double)quotaBytes
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  const ef_status_t status = ef_model_cache_set_quota(
      HandleFrom<ef_model_registry_t>(registry), quotaBytes > 0 ? (uint64_t)quotaBytes : 0);
  if (status != EF_OK) { RejectStatus(reject, status); return; }
  resolve(nil);
}

RCT_EXPORT_METHOD(modelCacheEvict:(double)registry
                  targetMaxBytes:(double)targetMaxBytes
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  uint64_t freed = 0;
  const ef_status_t status = ef_model_cache_evict(
      HandleFrom<ef_model_registry_t>(registry), targetMaxBytes > 0 ? (uint64_t)targetMaxBytes : 0, &freed);
  if (status != EF_OK) { RejectStatus(reject, status); return; }
  resolve(@((double)freed));
}

RCT_EXPORT_METHOD(modelRegistryReconcile:(double)registry
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_model_reconcile_report_t report;
    std::memset(&report, 0, sizeof report);
    report.struct_size = sizeof report;
    report.struct_version = EF_MODEL_RECONCILE_REPORT_VERSION;
    const ef_status_t status = ef_model_registry_reconcile(HandleFrom<ef_model_registry_t>(registry), &report);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve([NSString stringWithUTF8String:edgeflow::rnbridge::reconcileJson(report).dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(modelCheckCompatible:(double)registry
                  modelId:(NSString *)modelId
                  version:(double)version
                  variant:(NSString *)variant
                  snapshotJson:(NSString *)snapshotJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    std::unique_ptr<ParsedSnapshot> snapshot = ParseOptionalSnapshot(snapshotJson);
    if (!snapshot) throw std::runtime_error("snapshotJson is required");
    const std::string id = ToStd(modelId);
    const std::string var = ToStd(variant);
    ef_model_compatibility_result_t result;
    std::memset(&result, 0, sizeof result);
    result.struct_size = sizeof result;
    result.struct_version = EF_MODEL_COMPAT_RESULT_VERSION;
    const ef_status_t status = ef_model_check_compatible(
        HandleFrom<ef_model_registry_t>(registry), id.c_str(), (int64_t)version, var.c_str(),
        snapshot->get(), &result);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve([NSString stringWithUTF8String:edgeflow::rnbridge::compatibilityJson(result).dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(modelDiscoverCompatible:(double)registry
                  snapshotJson:(NSString *)snapshotJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    std::unique_ptr<ParsedSnapshot> snapshot = ParseOptionalSnapshot(snapshotJson);
    if (!snapshot) throw std::runtime_error("snapshotJson is required");
    size_t total = 0;
    ef_status_t status = ef_model_discover_compatible(
        HandleFrom<ef_model_registry_t>(registry), snapshot->get(), nullptr, 0, &total);
    std::vector<ef_model_compatibility_result_t> results;
    if (status != EF_OK && status != EF_RESOURCE_EXHAUSTED) { RejectStatus(reject, status); return; }
    if (total > 0) {
      results.resize(total);
      for (auto &entry : results) {
        std::memset(&entry, 0, sizeof entry);
        entry.struct_size = sizeof entry;
        entry.struct_version = EF_MODEL_COMPAT_RESULT_VERSION;
      }
      status = ef_model_discover_compatible(
          HandleFrom<ef_model_registry_t>(registry), snapshot->get(), results.data(), results.size(), &total);
      if (status != EF_OK) { RejectStatus(reject, status); return; }
    }
    Json out = Json::object();
    Json list = Json::array();
    const size_t count = std::min<size_t>(total, results.size());
    for (size_t i = 0; i < count; ++i) list.push(edgeflow::rnbridge::compatibilityJson(results[i]));
    out.set("results", list);
    out.set("total", Json(static_cast<int64_t>(total)));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

// ---------------------------------------------------------------------------
// M2 — trust & integrity
// ---------------------------------------------------------------------------

RCT_EXPORT_METHOD(trustSignedPayload:(NSString *)signedManifestJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    std::unique_ptr<ParsedSignedManifest> signedManifest(
        new ParsedSignedManifest(Json::parse(ToStd(signedManifestJson))));
    char buffer[4096];
    size_t needed = 0;
    ef_status_t status = ef_trust_signed_payload(signedManifest->get(), buffer, sizeof buffer, &needed);
    if (status == EF_INVALID_ARGUMENT && needed > sizeof buffer) {
      std::string grow(needed, '\0');
      status = ef_trust_signed_payload(signedManifest->get(), &grow[0], grow.size(), &needed);
      if (status != EF_OK) { RejectStatus(reject, status); return; }
      resolve([NSString stringWithUTF8String:grow.c_str()]);
      return;
    }
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve([NSString stringWithUTF8String:buffer]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(trustVerifyEd25519:(NSString *)publicKeyHex
                  messageBase64:(NSString *)messageBase64
                  signatureHex:(NSString *)signatureHex
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const std::vector<uint8_t> key = edgeflow::rnbridge::fromHex(ToStd(publicKeyHex), "publicKey");
    if (key.size() != EF_TRUST_PUBLIC_KEY_SIZE) throw std::runtime_error("publicKey must be 32 bytes hex");
    const std::vector<uint8_t> message = edgeflow::rnbridge::fromBase64(ToStd(messageBase64), "message");
    const std::vector<uint8_t> signature = edgeflow::rnbridge::fromHex(ToStd(signatureHex), "signature");
    if (signature.size() != EF_TRUST_SIGNATURE_SIZE) throw std::runtime_error("signature must be 64 bytes hex");
    uint32_t valid = 0;
    const ef_status_t status = ef_trust_verify_ed25519(
        key.data(), message.empty() ? nullptr : message.data(), message.size(), signature.data(), &valid);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve(@(valid != 0));
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(trustStoreCreate:(NSString *)storageRoot
                  keysJson:(NSString *)keysJson
                  minSignatures:(double)minSignatures
                  maxClockSkewSeconds:(double)maxClockSkewSeconds
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const std::string root = ToStd(storageRoot);
    ParsedTrustKeys keys(Json::parse(ToStd(keysJson)));
    ef_trust_store_config_t config;
    std::memset(&config, 0, sizeof config);
    config.struct_size = sizeof config;
    config.struct_version = EF_TRUST_STORE_CONFIG_VERSION;
    config.storage_root = root.c_str();
    config.keys = keys.data();
    config.key_count = keys.count();
    config.min_signatures = minSignatures > 0 ? (uint32_t)minSignatures : 1;
    config.max_clock_skew_seconds = maxClockSkewSeconds >= 0 ? (int64_t)maxClockSkewSeconds : 0;
    ef_trust_store_t *store = nullptr;
    const ef_status_t status = ef_trust_store_create(&config, &store);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve(@(HandleTo(store)));
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(trustStoreDestroy:(double)store
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  ef_trust_store_destroy(HandleFrom<ef_trust_store_t>(store));
  resolve(nil);
}

RCT_EXPORT_METHOD(trustStoreUpdateRoots:(double)store
                  keysJson:(NSString *)keysJson
                  minSignatures:(double)minSignatures
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ParsedTrustKeys keys(Json::parse(ToStd(keysJson)));
    const ef_status_t status = ef_trust_store_update_roots(
        HandleFrom<ef_trust_store_t>(store), keys.data(), keys.count(),
        minSignatures > 0 ? (uint32_t)minSignatures : 1);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve(nil);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(trustStoreResetState:(double)store
                  approved:(BOOL)approved
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    uint64_t prevVersion = 0;
    uint64_t prevEpoch = 0;
    const ef_status_t status = ef_trust_store_reset_state(
        HandleFrom<ef_trust_store_t>(store), approved ? EF_TRUST_RESET_APPROVED : 0, &prevVersion, &prevEpoch);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    Json out = Json::object();
    out.set("prevMetadataVersion", Json(static_cast<double>(prevVersion)));
    out.set("prevRollbackEpoch", Json(static_cast<double>(prevEpoch)));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(trustStoreGetState:(double)store
                  publisherId:(NSString *)publisherId
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_trust_state_t state;
    std::memset(&state, 0, sizeof state);
    state.struct_size = sizeof state;
    state.struct_version = EF_TRUST_STATE_VERSION;
    const std::string publisher = ToStd(publisherId);
    const ef_status_t status = ef_trust_store_get_state(
        HandleFrom<ef_trust_store_t>(store), publisher.c_str(), &state);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve([NSString stringWithUTF8String:edgeflow::rnbridge::trustStateJson(state).dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(trustVerifyManifest:(double)store
                  signedManifestJson:(NSString *)signedManifestJson
                  nowUnix:(double)nowUnix
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    std::unique_ptr<ParsedSignedManifest> signedManifest(
        new ParsedSignedManifest(Json::parse(ToStd(signedManifestJson))));
    ef_trust_verdict_report_t report;
    std::memset(&report, 0, sizeof report);
    report.struct_size = sizeof report;
    report.struct_version = EF_TRUST_VERDICT_VERSION;
    const ef_status_t status = ef_trust_verify_manifest(
        HandleFrom<ef_trust_store_t>(store), signedManifest->get(), (int64_t)nowUnix, &report);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve([NSString stringWithUTF8String:edgeflow::rnbridge::trustVerdictJson(report).dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(integrityVerifyFile:(NSString *)path
                  expectedSize:(double)expectedSize
                  expectedSha256:(NSString *)expectedSha256
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_integrity_result_t result;
    std::memset(&result, 0, sizeof result);
    result.struct_size = sizeof result;
    result.struct_version = EF_INTEGRITY_RESULT_VERSION;
    const std::string file = ToStd(path);
    const std::string digest = ToStd(expectedSha256);
    const ef_status_t status = ef_integrity_verify_file(
        file.c_str(), expectedSize > 0 ? (uint64_t)expectedSize : 0, digest.c_str(), &result);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve([NSString stringWithUTF8String:edgeflow::rnbridge::integrityJson(result).dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(modelImportSigned:(double)registry
                  trustStore:(double)trustStore
                  signedManifestJson:(NSString *)signedManifestJson
                  snapshotJson:(NSString *)snapshotJson
                  sourcePath:(NSString *)sourcePath
                  archiveTar:(BOOL)archiveTar
                  nowUnix:(double)nowUnix
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    std::unique_ptr<ParsedSignedManifest> signedManifest(
        new ParsedSignedManifest(Json::parse(ToStd(signedManifestJson))));
    std::unique_ptr<ParsedSnapshot> snapshot = ParseOptionalSnapshot(snapshotJson);
    ef_trust_verdict_report_t verdict;
    std::memset(&verdict, 0, sizeof verdict);
    verdict.struct_size = sizeof verdict;
    verdict.struct_version = EF_TRUST_VERDICT_VERSION;
    ef_model_record_t record;
    std::memset(&record, 0, sizeof record);
    record.struct_size = sizeof record;
    record.struct_version = EF_MODEL_RECORD_VERSION;
    const std::string path = ToStd(sourcePath);
    const ef_status_t status = ef_model_import_signed(
        HandleFrom<ef_model_registry_t>(registry), HandleFrom<ef_trust_store_t>(trustStore),
        signedManifest->get(), snapshot ? snapshot->get() : nullptr, path.c_str(),
        archiveTar ? EF_MODEL_IMPORT_SOURCE_ARCHIVE_TAR : 0, (int64_t)nowUnix, &verdict, &record);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    Json out = Json::object();
    out.set("verdict", edgeflow::rnbridge::trustVerdictJson(verdict));
    out.set("record", edgeflow::rnbridge::recordJson(record));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

// ---------------------------------------------------------------------------
// M3 — runtime capabilities, resolution, predictor creation
// ---------------------------------------------------------------------------

RCT_EXPORT_METHOD(runtimeProbeCapabilities:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  ef_runtime_capabilities_t caps;
  std::memset(&caps, 0, sizeof caps);
  caps.struct_size = sizeof caps;
  caps.struct_version = EF_RUNTIME_CAPABILITIES_VERSION;
  const ef_status_t status = ef_runtime_probe_capabilities(&caps);
  if (status != EF_OK) { RejectStatus(reject, status); return; }
  resolve([NSString stringWithUTF8String:edgeflow::rnbridge::runtimeCapabilitiesJson(caps).dump().c_str()]);
}

RCT_EXPORT_METHOD(runtimeCapabilitiesFinalize:(NSString *)capsJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ParsedRuntimeCapabilities parsed(Json::parse(ToStd(capsJson)));
    ef_runtime_capabilities_t copy = *parsed.get();
    const ef_status_t status = ef_runtime_capabilities_finalize(&copy);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve([NSString stringWithUTF8String:edgeflow::rnbridge::runtimeCapabilitiesJson(copy).dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(runtimeCapabilitiesSerialize:(NSString *)capsJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ParsedRuntimeCapabilities parsed(Json::parse(ToStd(capsJson)));
    char buffer[8192];
    size_t needed = 0;
    ef_status_t status = ef_runtime_capabilities_serialize(parsed.get(), buffer, sizeof buffer, &needed);
    if (status == EF_INVALID_ARGUMENT && needed > sizeof buffer) {
      std::string grow(needed, '\0');
      status = ef_runtime_capabilities_serialize(parsed.get(), &grow[0], grow.size(), &needed);
      if (status != EF_OK) { RejectStatus(reject, status); return; }
      resolve([NSString stringWithUTF8String:grow.c_str()]);
      return;
    }
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve([NSString stringWithUTF8String:buffer]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(runtimeCapabilitiesIsStale:(NSString *)snapshotJson
                  currentJson:(NSString *)currentJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    std::unique_ptr<ParsedRuntimeCapabilities> snapshot = ParseOptionalRuntimeCaps(snapshotJson);
    std::unique_ptr<ParsedRuntimeCapabilities> current = ParseOptionalRuntimeCaps(currentJson);
    ef_runtime_capabilities_t probed;
    std::memset(&probed, 0, sizeof probed);
    probed.struct_size = sizeof probed;
    probed.struct_version = EF_RUNTIME_CAPABILITIES_VERSION;
    if (!current) {
      const ef_status_t probe = ef_runtime_probe_capabilities(&probed);
      if (probe != EF_OK) { RejectStatus(reject, probe); return; }
    }
    if (!snapshot) throw std::runtime_error("snapshotJson is required");
    uint32_t stale = 0;
    const ef_status_t status = ef_runtime_capabilities_is_stale(
        snapshot->get(), current ? current->get() : &probed, &stale);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve(@(stale != 0));
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(runtimeResolveModel:(double)registry
                  modelId:(NSString *)modelId
                  version:(double)version
                  variant:(NSString *)variant
                  expectedManifestDigest:(NSString *)expectedManifestDigest
                  capsJson:(NSString *)capsJson
                  verdictJson:(NSString *)verdictJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    std::unique_ptr<ParsedRuntimeCapabilities> caps = ParseOptionalRuntimeCaps(capsJson);
    ef_runtime_capabilities_t probed;
    std::memset(&probed, 0, sizeof probed);
    probed.struct_size = sizeof probed;
    probed.struct_version = EF_RUNTIME_CAPABILITIES_VERSION;
    const ef_runtime_capabilities_t *capsPtr = nullptr;
    if (caps) {
      capsPtr = caps->get();
    } else {
      const ef_status_t probe = ef_runtime_probe_capabilities(&probed);
      if (probe != EF_OK) { RejectStatus(reject, probe); return; }
      capsPtr = &probed;
    }
    ef_trust_verdict_report_t verdict;
    std::memset(&verdict, 0, sizeof verdict);
    const ef_trust_verdict_report_t *verdictPtr = nullptr;
    if (verdictJson != nil && ![verdictJson isKindOfClass:[NSNull class]] && verdictJson.length > 0) {
      ParseVerdict(Json::parse(ToStd(verdictJson)), &verdict);
      verdictPtr = &verdict;
    }
    const std::string id = ToStd(modelId);
    const std::string var = ToStd(variant);
    std::string expected = ToStd(expectedManifestDigest);
    ef_runtime_resolution_t resolution;
    std::memset(&resolution, 0, sizeof resolution);
    resolution.struct_size = sizeof resolution;
    resolution.struct_version = EF_RUNTIME_RESOLUTION_VERSION;
    const ef_status_t status = ef_runtime_resolve_model(
        HandleFrom<ef_model_registry_t>(registry), id.c_str(), (int64_t)version, var.c_str(),
        expected.empty() ? nullptr : expected.c_str(), capsPtr, verdictPtr, &resolution);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve([NSString stringWithUTF8String:edgeflow::rnbridge::resolutionJson(resolution).dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(runtimePredictorCreate:(double)engineHandle
                  registry:(double)registry
                  resolutionJson:(NSString *)resolutionJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    std::unique_ptr<ParsedResolution> resolution(new ParsedResolution(Json::parse(ToStd(resolutionJson))));
    ef_predictor_t *predictor = nullptr;
    const ef_status_t status = ef_runtime_predictor_create(
        HandleFrom<ef_engine_t>(engineHandle), HandleFrom<ef_model_registry_t>(registry), resolution->get(), &predictor);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve(@(HandleTo(predictor)));
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

@end