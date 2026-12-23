
#include <jni.h>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "EdgeFlowBridge.h"
#include "adapter/executorch/register_builtin.h"

namespace rn = edgeflow::rnbridge;
namespace edgeflow::adapter::executorch { void register_builtin_runtime_provider(); }
namespace et = edgeflow::adapter::executorch;

static std::map<int64_t, std::string> g_engineRoots;
static bool g_registered = false;
static void ensureRegistered() {
  if (!g_registered) { et::register_builtin_resolver(); et::register_builtin_runtime_provider(); g_registered = true; }
}
static std::string okVal(const rn::Json& v) { rn::Json o = rn::Json::object(); o.set("ok", rn::Json(true)); o.set("value", v); return o.dump(); }
static std::string okNull() { rn::Json o = rn::Json::object(); o.set("ok", rn::Json(true)); o.set("value", rn::Json()); return o.dump(); }
static std::string errJson(ef_status_t s, const std::string& msg) {
  rn::Json o = rn::Json::object(); o.set("ok", rn::Json(false)); o.set("status", rn::Json((int64_t)s)); o.set("message", rn::Json(msg)); return o.dump();
}
static std::string errStatus(ef_status_t s) {
  const char* m = ef_last_error_message(); std::string msg = (m && m[0]) ? m : ef_status_string(s); return errJson(s, msg);
}
template <typename T> static T* H(double v) { return reinterpret_cast<T*>(static_cast<intptr_t>(static_cast<int64_t>(v))); }
static double ToH(const void* p) { return static_cast<double>(static_cast<int64_t>(reinterpret_cast<intptr_t>(p))); }
static void initVerdict(ef_trust_verdict_report_t* v) { std::memset(v, 0, sizeof *v); v->struct_size = sizeof *v; v->struct_version = EF_TRUST_VERDICT_VERSION; }
static void parseVerdict(const rn::Json& j, ef_trust_verdict_report_t* v) {
  initVerdict(v);
  v->verdict = static_cast<ef_trust_verdict_t>(j.i64("verdict", 0));
  rn::copyFixed(v->publisher_id, sizeof v->publisher_id, j.str("publisherId", ""));
  rn::copyFixed(v->key_id, sizeof v->key_id, j.str("keyId", ""));
  rn::copyFixed(v->manifest_digest, sizeof v->manifest_digest, j.str("manifestDigest", ""));
  rn::copyFixed(v->metadata_digest, sizeof v->metadata_digest, j.str("metadataDigest", ""));
  v->metadata_version = j.u64("metadataVersion", 0); v->rollback_epoch = j.u64("rollbackEpoch", 0);
  v->issued_at_unix = j.i64("issuedAt", 0); v->expires_at_unix = j.i64("expiresAt", 0);
  v->valid_signatures = j.u32("validSignatures", 0); v->required_signatures = j.u32("requiredSignatures", 0);
  rn::copyFixed(v->reason, sizeof v->reason, j.str("reason", ""));
}
static bool optString(const rn::Json& a, size_t i, std::string* out) {
  if (i >= a.size()) return false;
  const rn::Json& v = a.at(i);
  if (v.isNull()) return false;
  *out = v.asString(); return true;
}

static std::string dispatch(const std::string& m, const rn::Json& a) {
  ensureRegistered();
  try {
  // ---------------- EdgeFlow (M0) ----------------
  if (m == "createEngine") {
    const uint32_t maxSessions = (uint32_t)a.at(0).asI64();
    std::string root = a.at(1).asString();
    std::error_code ec; std::filesystem::create_directories(root, ec);
    ef_engine_config_t cfg; std::memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg; cfg.struct_version = EF_ENGINE_CONFIG_VERSION;
    cfg.max_sessions = maxSessions; cfg.storage_root = root.c_str();
    ef_engine_t* engine = nullptr;
    ef_status_t s = ef_engine_create(&cfg, &engine);
    if (s != EF_OK) return errStatus(s);
    g_engineRoots[(int64_t)reinterpret_cast<intptr_t>(engine)] = root;
    return okVal(rn::Json(ToH(engine)));
  }
  if (m == "destroyEngine") { ef_engine_destroy(H<ef_engine_t>(a.at(0).asNumber())); return okNull(); }
  if (m == "createPredictor") {
    ef_engine_t* engine = H<ef_engine_t>(a.at(0).asNumber());
    std::string name = a.at(1).asString();
    std::string path = name;
    if (!name.empty() && name[0] != '/') {
      auto it = g_engineRoots.find((int64_t)reinterpret_cast<intptr_t>(engine));
      if (it != g_engineRoots.end()) path = it->second + "/" + name;
    }
    ef_predictor_t* p = nullptr;
    ef_status_t s = ef_predictor_create(engine, path.c_str(), &p);
    if (s != EF_OK) return errStatus(s);
    return okVal(rn::Json(ToH(p)));
  }
  if (m == "warmPredictor") { ef_status_t s = ef_predictor_warm(H<ef_predictor_t>(a.at(0).asNumber())); return s == EF_OK ? okNull() : errStatus(s); }
  if (m == "destroyPredictor") { ef_predictor_destroy(H<ef_predictor_t>(a.at(0).asNumber())); return okNull(); }
  if (m == "predictorSpec") {
    ef_tensor_desc_t d; std::memset(&d, 0, sizeof d); d.struct_size = sizeof d; d.struct_version = EF_TENSOR_DESC_VERSION;
    ef_predictor_t* p = H<ef_predictor_t>(a.at(0).asNumber());
    bool isInput = a.at(1).asBool();
    ef_status_t s = isInput ? ef_predictor_input_spec(p, &d) : ef_predictor_output_spec(p, &d);
    if (s != EF_OK) return errStatus(s);
    rn::Json o = rn::Json::object();
    o.set("dtype", rn::Json((int64_t)d.dtype)); o.set("rank", rn::Json((int64_t)d.rank));
    rn::Json shape = rn::Json::array();
    for (uint32_t i = 0; i < d.rank && i < EF_MAX_TENSOR_RANK; ++i) shape.push(rn::Json((double)d.shape[i]));
    o.set("shape", shape); o.set("dataSize", rn::Json((double)d.data_size));
    return okVal(o);
  }
  if (m == "predict") {
    ef_predictor_t* p = H<ef_predictor_t>(a.at(0).asNumber());
    const std::vector<uint8_t> bytes = rn::fromBase64(a.at(1).asString(), "input");
    ef_tensor_desc_t d; std::memset(&d, 0, sizeof d); d.struct_size = sizeof d; d.struct_version = EF_TENSOR_DESC_VERSION;
    ef_status_t s = ef_predictor_input_spec(p, &d);
    if (s != EF_OK) return errStatus(s);
    std::vector<uint8_t> owned = bytes;
    d.data = owned.empty() ? nullptr : owned.data(); d.data_size = owned.size();
    ef_buf_t* buf = nullptr;
    s = ef_predictor_predict(p, &d, &buf);
    if (s != EF_OK) return errStatus(s);
    const void* view = nullptr; size_t size = 0;
    s = ef_buf_data(buf, &view, &size);
    std::string encoded;
    if (s == EF_OK) encoded = rn::toBase64(static_cast<const uint8_t*>(view), size);
    ef_buf_release(buf);
    if (s != EF_OK) return errStatus(s);
    return okVal(rn::Json(encoded));
  }
  // ---------------- EdgeFlowModel (M1-M3) ----------------
  if (m == "runtimeProbeCapabilities") {
    ef_runtime_capabilities_t caps; std::memset(&caps, 0, sizeof caps);
    caps.struct_size = sizeof caps; caps.struct_version = EF_RUNTIME_CAPABILITIES_VERSION;
    ef_status_t s = ef_runtime_probe_capabilities(&caps);
    if (s != EF_OK) return errStatus(s);
    return okVal(rn::runtimeCapabilitiesJson(caps));
  }
  if (m == "trustStoreCreate") {
    std::string root = a.at(0).asString();
    const rn::Json keysJson = rn::Json::parse(a.at(1).asString());
    rn::ParsedTrustKeys keys(keysJson);
    ef_trust_store_config_t cfg; std::memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg; cfg.struct_version = EF_TRUST_STORE_CONFIG_VERSION;
    cfg.storage_root = root.c_str(); cfg.keys = keys.data(); cfg.key_count = keys.count();
    cfg.min_signatures = (uint32_t)a.at(2).asI64(); cfg.max_clock_skew_seconds = (int64_t)a.at(3).asI64();
    ef_trust_store_t* store = nullptr;
    ef_status_t s = ef_trust_store_create(&cfg, &store);
    if (s != EF_OK) return errStatus(s);
    return okVal(rn::Json(ToH(store)));
  }
  if (m == "trustStoreDestroy") { ef_trust_store_destroy(H<ef_trust_store_t>(a.at(0).asNumber())); return okNull(); }
  if (m == "trustVerifyManifest") {
    std::unique_ptr<rn::ParsedSignedManifest> sm(new rn::ParsedSignedManifest(rn::Json::parse(a.at(1).asString())));
    ef_trust_verdict_report_t v; initVerdict(&v);
    ef_status_t s = ef_trust_verify_manifest(H<ef_trust_store_t>(a.at(0).asNumber()), sm->get(), (int64_t)a.at(2).asNumber(), &v);
    if (s != EF_OK) return errStatus(s);
    return okVal(rn::trustVerdictJson(v));
  }
  if (m == "integrityVerifyFile") {
    std::string path = a.at(0).asString(), sha = a.at(2).asString();
    ef_integrity_result_t r; std::memset(&r, 0, sizeof r); r.struct_size = sizeof r; r.struct_version = EF_INTEGRITY_RESULT_VERSION;
    ef_status_t s = ef_integrity_verify_file(path.c_str(), (uint64_t)a.at(1).asNumber(), sha.c_str(), &r);
    if (s != EF_OK) return errStatus(s);
    return okVal(rn::integrityJson(r));
  }
  if (m == "modelRegistryCreate") {
    std::string root = a.at(0).asString();
    ef_model_registry_config_t cfg; std::memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg; cfg.struct_version = EF_MODEL_REGISTRY_CONFIG_VERSION;
    cfg.storage_root = root.c_str(); cfg.cache_quota_bytes = (uint64_t)a.at(1).asNumber();
    ef_model_registry_t* reg = nullptr;
    ef_status_t s = ef_model_registry_create(&cfg, &reg);
    if (s != EF_OK) return errStatus(s);
    return okVal(rn::Json(ToH(reg)));
  }
  if (m == "modelRegistryDestroy") { ef_model_registry_destroy(H<ef_model_registry_t>(a.at(0).asNumber())); return okNull(); }
  if (m == "modelRegistryReconcile") {
    ef_model_reconcile_report_t r; std::memset(&r, 0, sizeof r);
    r.struct_size = sizeof r; r.struct_version = EF_MODEL_RECONCILE_REPORT_VERSION;
    ef_status_t s = ef_model_registry_reconcile(H<ef_model_registry_t>(a.at(0).asNumber()), &r);
    if (s != EF_OK) return errStatus(s);
    return okVal(rn::reconcileJson(r));
  }
  if (m == "modelCacheStats") {
    ef_model_cache_stats_t st; std::memset(&st, 0, sizeof st);
    st.struct_size = sizeof st; st.struct_version = EF_MODEL_CACHE_STATS_VERSION;
    ef_status_t s = ef_model_cache_stats(H<ef_model_registry_t>(a.at(0).asNumber()), &st);
    if (s != EF_OK) return errStatus(s);
    return okVal(rn::cacheStatsJson(st));
  }
  if (m == "modelImportSigned") {
    std::unique_ptr<rn::ParsedSignedManifest> sm(new rn::ParsedSignedManifest(rn::Json::parse(a.at(2).asString())));
    std::string snapStr; std::unique_ptr<rn::ParsedSnapshot> snap;
    if (optString(a, 3, &snapStr) && !snapStr.empty()) snap.reset(new rn::ParsedSnapshot(rn::Json::parse(snapStr)));
    std::string path = a.at(4).asString();
    uint32_t flags = a.at(5).asBool() ? EF_MODEL_IMPORT_SOURCE_ARCHIVE_TAR : 0;
    ef_trust_verdict_report_t v; initVerdict(&v);
    ef_model_record_t rec; std::memset(&rec, 0, sizeof rec);
    rec.struct_size = sizeof rec; rec.struct_version = EF_MODEL_RECORD_VERSION;
    ef_status_t s = ef_model_import_signed(H<ef_model_registry_t>(a.at(0).asNumber()), H<ef_trust_store_t>(a.at(1).asNumber()),
        sm->get(), snap ? snap->get() : nullptr, path.c_str(), flags, (int64_t)a.at(6).asNumber(), &v, &rec);
    if (s != EF_OK) return errStatus(s);
    rn::Json o = rn::Json::object(); o.set("verdict", rn::trustVerdictJson(v)); o.set("record", rn::recordJson(rec));
    return okVal(o);
  }
  if (m == "modelActivate") {
    std::string id = a.at(1).asString(), variant = a.at(3).asString();
    uint64_t gen = 0;
    ef_status_t s = ef_model_activate(H<ef_model_registry_t>(a.at(0).asNumber()), id.c_str(), (int64_t)a.at(2).asNumber(),
        variant.c_str(), (uint64_t)a.at(4).asNumber(), &gen);
    if (s != EF_OK) return errStatus(s);
    return okVal(rn::Json((double)gen));
  }
  if (m == "modelAcquireLease") {
    std::string id = a.at(1).asString(), variant = a.at(3).asString();
    ef_model_lease_t* lease = nullptr;
    ef_model_record_t rec; std::memset(&rec, 0, sizeof rec); rec.struct_size = sizeof rec; rec.struct_version = EF_MODEL_RECORD_VERSION;
    ef_status_t s = ef_model_acquire_lease(H<ef_model_registry_t>(a.at(0).asNumber()), id.c_str(), (int64_t)a.at(2).asNumber(),
        variant.c_str(), &lease, &rec);
    if (s != EF_OK) return errStatus(s);
    rn::Json o = rn::Json::object(); o.set("lease", rn::Json(ToH(lease))); o.set("record", rn::recordJson(rec));
    return okVal(o);
  }
  if (m == "modelLeaseRelease") { ef_model_lease_release(H<ef_model_lease_t>(a.at(0).asNumber())); return okNull(); }
  if (m == "modelCheckCompatible") {
    std::string id = a.at(1).asString(), variant = a.at(3).asString();
    std::unique_ptr<rn::ParsedSnapshot> snap(new rn::ParsedSnapshot(rn::Json::parse(a.at(4).asString())));
    ef_model_compatibility_result_t r; std::memset(&r, 0, sizeof r);
    r.struct_size = sizeof r; r.struct_version = EF_MODEL_COMPAT_RESULT_VERSION;
    ef_status_t s = ef_model_check_compatible(H<ef_model_registry_t>(a.at(0).asNumber()), id.c_str(), (int64_t)a.at(2).asNumber(),
        variant.c_str(), snap->get(), &r);
    if (s != EF_OK) return errStatus(s);
    return okVal(rn::compatibilityJson(r));
  }
  if (m == "runtimeResolveModel") {
    std::string id = a.at(1).asString(), variant = a.at(3).asString();
    std::string expected, capsStr, verdictStr; std::unique_ptr<rn::ParsedRuntimeCapabilities> caps;
    std::unique_ptr<ef_trust_verdict_report_t> verdict;
    if (optString(a, 4, &expected) && expected.empty()) expected.clear();
    if (optString(a, 5, &capsStr) && !capsStr.empty()) caps.reset(new rn::ParsedRuntimeCapabilities(rn::Json::parse(capsStr)));
    if (optString(a, 6, &verdictStr) && !verdictStr.empty()) { verdict.reset(new ef_trust_verdict_report_t); parseVerdict(rn::Json::parse(verdictStr), verdict.get()); }
    ef_runtime_capabilities_t probed; std::memset(&probed, 0, sizeof probed);
    probed.struct_size = sizeof probed; probed.struct_version = EF_RUNTIME_CAPABILITIES_VERSION;
    const ef_runtime_capabilities_t* capsPtr = caps ? caps->get() : nullptr;
    if (!capsPtr) { ef_status_t ps = ef_runtime_probe_capabilities(&probed); if (ps != EF_OK) return errStatus(ps); capsPtr = &probed; }
    ef_runtime_resolution_t res; std::memset(&res, 0, sizeof res);
    res.struct_size = sizeof res; res.struct_version = EF_RUNTIME_RESOLUTION_VERSION;
    ef_status_t s = ef_runtime_resolve_model(H<ef_model_registry_t>(a.at(0).asNumber()), id.c_str(), (int64_t)a.at(2).asNumber(),
        variant.c_str(), expected.empty() ? nullptr : expected.c_str(), capsPtr, verdict ? verdict.get() : nullptr, &res);
    if (s != EF_OK) return errStatus(s);
    return okVal(rn::resolutionJson(res));
  }
  if (m == "runtimePredictorCreate") {
    std::unique_ptr<rn::ParsedResolution> res(new rn::ParsedResolution(rn::Json::parse(a.at(2).asString())));
    ef_predictor_t* p = nullptr;
    ef_status_t s = ef_runtime_predictor_create(H<ef_engine_t>(a.at(0).asNumber()), H<ef_model_registry_t>(a.at(1).asNumber()), res->get(), &p);
    if (s != EF_OK) return errStatus(s);
    return okVal(rn::Json(ToH(p)));
  }
  return errJson(EF_NOT_SUPPORTED, "method not bound on Android: " + m);
  } catch (const std::exception& e) {
    return errJson(EF_INVALID_ARGUMENT, e.what());
  }
}

extern "C" JNIEXPORT jstring JNICALL Java_com_harsimranjit_edgeflowlens_EdgeFlowJni_call(JNIEnv* env, jclass, jstring jmethod, jstring jargs) {
  const char* m = env->GetStringUTFChars(jmethod, nullptr);
  const char* a = env->GetStringUTFChars(jargs, nullptr);
  std::string out;
  try { out = dispatch(std::string(m ? m : ""), rn::Json::parse(a ? a : "[]")); }
  catch (const std::exception& e) { out = errJson(EF_INVALID_ARGUMENT, e.what()); }
  if (m) env->ReleaseStringUTFChars(jmethod, m);
  if (a) env->ReleaseStringUTFChars(jargs, a);
  return env->NewStringUTF(out.c_str());
}
