// Android device smoke: M1 signed import -> M2 verdict -> M3 resolve -> predict -> M4 session -> M7 telemetry.
#include "EdgeFlowBridge.h"
#include "adapter/executorch/register_builtin.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace edgeflow::rnbridge;
namespace ef = edgeflow;
namespace edgeflow::adapter::executorch { void register_builtin_runtime_provider(); }

static std::string readFile(const std::string& p) {
  std::ifstream in(p);
  if (!in) throw std::runtime_error("cannot open " + p);
  std::ostringstream ss; ss << in.rdbuf(); return ss.str();
}
static const char* st(ef_status_t s) { return ef_status_string(s); }

int main(int argc, char** argv) {
  const std::string base = argc > 1 ? argv[1] : ".";
  try {
    edgeflow::adapter::executorch::register_builtin_resolver();
    edgeflow::adapter::executorch::register_builtin_runtime_provider();
    const int64_t now = (int64_t)time(nullptr);
    ParsedSignedManifest sm(Json::parse(readFile(base + "/facemesh.signed.json")));
    ParsedTrustKeys keys(Json::parse(readFile(base + "/facemesh.root.json")));

    ef_trust_store_config_t tc; std::memset(&tc, 0, sizeof tc);
    tc.struct_size = sizeof tc; tc.struct_version = EF_TRUST_STORE_CONFIG_VERSION;
    const std::string trustRoot = base + "/storage/trust";
    tc.storage_root = trustRoot.c_str();
    tc.keys = keys.data(); tc.key_count = keys.count(); tc.min_signatures = 1;
    ef_trust_store_t* store = nullptr;
    ef_status_t s = ef_trust_store_create(&tc, &store);
    printf("trust_store_create=%d(%s)\n", (int)s, st(s));
    ef_trust_verdict_report_t verdict; std::memset(&verdict, 0, sizeof verdict);
    verdict.struct_size = sizeof verdict; verdict.struct_version = EF_TRUST_VERDICT_VERSION;
    s = ef_trust_verify_manifest(store, sm.get(), now, &verdict);
    printf("trust_verify=%d verdict=%d valid_sigs=%u key=%s publisher=%s\n", (int)s, (int)verdict.verdict,
           verdict.valid_signatures, verdict.key_id, verdict.publisher_id);

    ef_model_registry_config_t rcfg; std::memset(&rcfg, 0, sizeof rcfg);
    rcfg.struct_size = sizeof rcfg; rcfg.struct_version = EF_MODEL_REGISTRY_CONFIG_VERSION;
    const std::string regRoot = base + "/storage/registry";
    rcfg.storage_root = regRoot.c_str();
    ef_model_registry_t* reg = nullptr;
    s = ef_model_registry_create(&rcfg, &reg);
    printf("registry_create=%d(%s)\n", (int)s, st(s));
    ef_model_reconcile_report_t rep; std::memset(&rep, 0, sizeof rep);
    rep.struct_size = sizeof rep; rep.struct_version = EF_MODEL_RECONCILE_REPORT_VERSION;
    s = ef_model_registry_reconcile(reg, &rep);
    printf("reconcile=%d(%s) corrupt=%u\n", (int)s, st(s), rep.corrupt_metadata);

    ef_model_record_t rec; std::memset(&rec, 0, sizeof rec);
    rec.struct_size = sizeof rec; rec.struct_version = EF_MODEL_RECORD_VERSION;
    ef_trust_verdict_report_t iverdict; std::memset(&iverdict, 0, sizeof iverdict);
    iverdict.struct_size = sizeof iverdict; iverdict.struct_version = EF_TRUST_VERDICT_VERSION;
    const std::string modelPath = base + "/facemesh.pte";
    s = ef_model_import_signed(reg, store, sm.get(), nullptr, modelPath.c_str(), 0, now, &iverdict, &rec);
    printf("import_signed=%d(%s) verdict=%d state=%d version=%lld digest=%.16s\n", (int)s, st(s), (int)iverdict.verdict,
           (int)rec.state, (long long)rec.version, rec.manifest_digest);
    if (s != EF_OK) return 1;
    uint64_t gen = 0;
    s = ef_model_activate(reg, rec.model_id, rec.version, rec.variant, 0, &gen);
    printf("activate=%d(%s) generation=%llu\n", (int)s, st(s), (unsigned long long)gen);

    ef_runtime_capabilities_t caps; std::memset(&caps, 0, sizeof caps);
    caps.struct_size = sizeof caps; caps.struct_version = EF_RUNTIME_CAPABILITIES_VERSION;
    s = ef_runtime_probe_capabilities(&caps);
    printf("runtime_probe=%d(%s) runtime=%s %s snapshot=%.12s ops_known=%u backend=%s\n", (int)s, st(s),
           caps.runtime_id, caps.runtime_version, caps.snapshot_key, caps.operator_inventory_known, caps.configured_backend);

    ef_runtime_resolution_t res; std::memset(&res, 0, sizeof res);
    res.struct_size = sizeof res; res.struct_version = EF_RUNTIME_RESOLUTION_VERSION;
    s = ef_runtime_resolve_model(reg, rec.model_id, rec.version, rec.variant, rec.manifest_digest, &caps, &verdict, &res);
    printf("resolve=%d(%s) state=%d verdict=%d reasons=0x%x detail=%s\n", (int)s, st(s), (int)res.state, (int)res.verdict, res.reasons, res.detail);
    if (s != EF_OK) return 2;

    ef_engine_config_t ecfg; std::memset(&ecfg, 0, sizeof ecfg);
    ecfg.struct_size = sizeof ecfg; ecfg.struct_version = EF_ENGINE_CONFIG_VERSION;
    const std::string engRoot = base + "/storage";
    ecfg.storage_root = engRoot.c_str(); ecfg.max_sessions = 1;
    ef_engine_t* engine = nullptr;
    s = ef_engine_create(&ecfg, &engine);
    printf("engine_create=%d(%s)\n", (int)s, st(s));
    ef_predictor_t* predictor = nullptr;
    s = ef_runtime_predictor_create(engine, reg, &res, &predictor);
    printf("runtime_predictor_create=%d(%s)\n", (int)s, st(s));
    if (s != EF_OK) return 3;

    ef_tensor_desc_t in; std::memset(&in, 0, sizeof in);
    in.struct_size = sizeof in; in.struct_version = EF_TENSOR_DESC_VERSION;
    s = ef_predictor_input_spec(predictor, &in);
    size_t elem = 1; for (uint32_t i = 0; i < in.rank; ++i) elem *= (size_t)in.shape[i];
    std::vector<float> input(elem, 0.25f);
    in.data = input.data(); in.data_size = input.size() * sizeof(float);
    printf("input_spec=%d dtype=%d rank=%u dims=%lldx%lldx%lldx%lld bytes=%zu\n", (int)s, (int)in.dtype, in.rank,
           (long long)in.shape[0], (long long)in.shape[1], (long long)in.shape[2], (long long)in.shape[3], in.data_size);
    ef_buf_t* out1 = nullptr;
    auto t0 = std::chrono::steady_clock::now();
    s = ef_predictor_predict(predictor, &in, &out1);
    auto t1 = std::chrono::steady_clock::now();
    double ms1 = std::chrono::duration<double, std::milli>(t1 - t0).count();
    const void* view = nullptr; size_t size = 0;
    if (s == EF_OK) ef_buf_data(out1, &view, &size);
    const float* of = static_cast<const float*>(view);
    printf("predict=%d(%s) bytes=%zu ms=%.2f out[0..2]=%.5f,%.5f,%.5f presence=%.5f\n", (int)s, st(s), size, ms1,
           size >= 12 ? of[0] : 0.f, size >= 12 ? of[1] : 0.f, size >= 12 ? of[2] : 0.f, size >= 1405 * 4 ? of[1404] : -1.f);
    if (out1) ef_buf_release(out1);

    // warm second predict for timing
    ef_buf_t* out2 = nullptr;
    t0 = std::chrono::steady_clock::now();
    s = ef_predictor_predict(predictor, &in, &out2);
    t1 = std::chrono::steady_clock::now();
    const void* v2 = nullptr; size_t sz2 = 0; if (s == EF_OK) ef_buf_data(out2, &v2, &sz2);
    const float* o2 = static_cast<const float*>(v2);
    printf("predict_warm=%d(%s) ms=%.2f presence=%.5f\n", (int)s, st(s),
           std::chrono::duration<double, std::milli>(t1 - t0).count(), sz2 >= 1405 * 4 ? o2[1404] : -1.f);
    if (out2) ef_buf_release(out2);

    // M4 session manager + lease execute
    ef_session_manager_config_t scfg; std::memset(&scfg, 0, sizeof scfg);
    scfg.struct_size = sizeof scfg; scfg.struct_version = EF_SESSION_MANAGER_CONFIG_VERSION;
    scfg.registry = reg; scfg.max_sessions = 2; scfg.max_active_leases_per_session = 2;
    scfg.max_concurrent_executions = 1; scfg.quarantine_failure_threshold = 3;
    scfg.memory_budget_bytes = 512ull * 1024 * 1024; scfg.safety_reserve_bytes = 64ull * 1024 * 1024;
    scfg.model_residency_estimate_bytes = 32ull * 1024 * 1024; scfg.working_set_estimate_bytes = 64ull * 1024 * 1024;
    ef_session_manager_t* mgr = nullptr;
    s = ef_session_manager_create(&scfg, &mgr);
    printf("session_manager_create=%d(%s)\n", (int)s, st(s));
    ef_session_open_options_t opts; std::memset(&opts, 0, sizeof opts);
    opts.struct_size = sizeof opts; opts.struct_version = EF_SESSION_OPEN_OPTIONS_VERSION;
    opts.device_platform = "android-arm64"; opts.execution_config = "sync-default"; opts.precision = "fp32"; opts.backend = "cpu";
    ef_session_t* session = nullptr;
    s = ef_session_open(mgr, &res, &opts, &session);
    printf("session_open=%d(%s)\n", (int)s, st(s));
    if (s == EF_OK) {
      ef_session_lease_t* lease = nullptr;
      s = ef_session_lease_acquire(session, &lease);
      ef_buf_t* out3 = nullptr;
      auto t2 = std::chrono::steady_clock::now();
      ef_status_t s3 = ef_session_lease_execute(lease, &in, &out3);
      auto t3 = std::chrono::steady_clock::now();
      const void* v3 = nullptr; size_t sz3 = 0; if (s3 == EF_OK) ef_buf_data(out3, &v3, &sz3);
      const float* o3 = static_cast<const float*>(v3);
      printf("session_lease_execute=%d(%s) lease_acquire=%d ms=%.2f bytes=%zu presence=%.5f\n", (int)s3, st(s3), (int)s,
             std::chrono::duration<double, std::milli>(t3 - t2).count(), sz3, sz3 >= 1405 * 4 ? o3[1404] : -1.f);
      if (out3) ef_buf_release(out3);
      if (lease) { ef_session_lease_release(lease); ef_session_lease_t* dummy = lease; (void)dummy; }
      ef_session_manager_stats_t stats; std::memset(&stats, 0, sizeof stats);
      stats.struct_size = sizeof stats; stats.struct_version = EF_SESSION_MANAGER_STATS_VERSION;
      s = ef_session_manager_get_stats(mgr, &stats);
      printf("session_stats=%d(%s) total=%u ready=%u accounts=%llu\n", (int)s, st(s), stats.sessions_total, stats.sessions_ready,
             (unsigned long long)stats.accounted_bytes);
      ef_session_close(session);
      ef_session_release(session);
    }
    if (mgr) ef_session_manager_destroy(mgr);

    // M7 telemetry: configure before? (events from above used no sink) — emit + report
    ef_telemetry_config_t tcfg; std::memset(&tcfg, 0, sizeof tcfg);
    tcfg.struct_size = sizeof tcfg; tcfg.struct_version = EF_TELEMETRY_CONFIG_VERSION;
    tcfg.enabled = 1; tcfg.export_enabled = 1; tcfg.capacity = 128; tcfg.export_batch_max = 16; tcfg.sampling_divisor = 1;
    ef_telemetry_t* tele = nullptr;
    s = ef_telemetry_configure(&tcfg, &tele);
    printf("telemetry_configure=%d(%s)\n", (int)s, st(s));
    if (s == EF_OK) {
      ef_telemetry_event_t ev; std::memset(&ev, 0, sizeof ev);
      ev.struct_size = sizeof ev; ev.struct_version = EF_TELEMETRY_EVENT_VERSION;
      ev.event_code = EF_TELEMETRY_EVENT_ERROR; ev.timestamp_monotonic_ns = 123456789;
      ev.model_digest[0] = '\0';
      ef_status_t se = ef_telemetry_emit(tele, &ev);
      ef_telemetry_report_t trep; std::memset(&trep, 0, sizeof trep);
      trep.struct_size = sizeof trep; trep.struct_version = EF_TELEMETRY_REPORT_VERSION;
      ef_status_t sr = ef_telemetry_report(tele, &trep);
      printf("telemetry_emit=%d(%s) report=%d(%s) accepted=%u stored=%u capacity=%u\n", (int)se, st(se), (int)sr, st(sr),
             trep.events_accepted, trep.records_stored, trep.records_capacity);
      ef_telemetry_destroy(tele);
    }

    ef_predictor_destroy(predictor);
    ef_engine_destroy(engine);
    ef_model_registry_destroy(reg);
    ef_trust_store_destroy(store);
    printf("SMOKE_DONE\n");
    return 0;
  } catch (const std::exception& e) {
    printf("EXCEPTION: %s\n", e.what());
    return 99;
  }
}
