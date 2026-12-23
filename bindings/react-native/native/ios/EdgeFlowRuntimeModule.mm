// EdgeFlow iOS React Native module: domain workflows over the frozen C ABI.
//
// M4 sessions & leases (this file's first block; further milestones append below):
// session manager over the M1 model registry, keyed session pool with leases,
// serialized per-session execution and EdgeFlow resource-governor accounting.
//
// JSON text crosses the bridge for value structs; tensor payloads arrive as JSON
// { dtype, dims, dataBase64 } and results return { dataBase64, byteLength }.
// Every exported function is an async promise on the module method queue.
#import <Foundation/Foundation.h>
#import <React/RCTBridgeModule.h>

#include <edgeflow/edgeflow.h>
#include "adapter/executorch/register_builtin.h"
#include "EdgeFlowBridge.h"

#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace edgeflow::adapter::executorch {
void register_builtin_runtime_provider();
}

namespace {

using edgeflow::rnbridge::Json;
using edgeflow::rnbridge::ParsedResolution;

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

void ResolveString(NSString **field, const Json &obj, const std::string &key, std::deque<std::string> &pool) {
  pool.push_back(obj.str(key, ""));
  *field = [NSString stringWithUTF8String:pool.back().c_str()];
}

Json sessionInfoJson(const ef_session_info_t &info) {
  Json out = Json::object();
  Json key = Json::object();
  key.set("modelId", Json(info.key.model_id));
  key.set("version", Json(info.key.version));
  key.set("variant", Json(info.key.variant));
  key.set("manifestDigest", Json(info.key.manifest_digest));
  key.set("artifactSha256", Json(info.key.artifact_sha256));
  key.set("artifactBytes", Json(static_cast<double>(info.key.artifact_bytes)));
  key.set("runtimeId", Json(info.key.runtime_id));
  key.set("runtimeVersion", Json(info.key.runtime_version));
  key.set("buildId", Json(info.key.build_id));
  key.set("devicePlatform", Json(info.key.device_platform));
  key.set("executionConfig", Json(info.key.execution_config));
  key.set("precision", Json(info.key.precision));
  key.set("backend", Json(info.key.backend));
  key.set("keyDigest", Json(info.key.key_digest));
  out.set("key", key);
  out.set("state", Json(static_cast<int64_t>(info.state)));
  out.set("activeLeases", Json(static_cast<int64_t>(info.active_leases)));
  out.set("maxActiveLeases", Json(static_cast<int64_t>(info.max_active_leases)));
  out.set("consecutiveFailures", Json(static_cast<int64_t>(info.consecutive_failures)));
  out.set("loadAttempt", Json(static_cast<int64_t>(info.load_attempt)));
  out.set("reservedModelBytes", Json(static_cast<double>(info.reserved_model_bytes)));
  out.set("reservedRuntimeOverheadBytes", Json(static_cast<double>(info.reserved_runtime_overhead_bytes)));
  out.set("reservedWorkingSetBytes", Json(static_cast<double>(info.reserved_working_set_bytes)));
  out.set("quarantineReason", Json(info.quarantine_reason));
  return out;
}

Json sessionStatsJson(const ef_session_manager_stats_t &s) {
  Json out = Json::object();
  out.set("sessionsTotal", Json(static_cast<int64_t>(s.sessions_total)));
  out.set("sessionsLoading", Json(static_cast<int64_t>(s.sessions_loading)));
  out.set("sessionsReady", Json(static_cast<int64_t>(s.sessions_ready)));
  out.set("sessionsDraining", Json(static_cast<int64_t>(s.sessions_draining)));
  out.set("sessionsQuarantined", Json(static_cast<int64_t>(s.sessions_quarantined)));
  out.set("sessionsClosed", Json(static_cast<int64_t>(s.sessions_closed)));
  out.set("activeLeases", Json(static_cast<int64_t>(s.active_leases)));
  out.set("activeExecutions", Json(static_cast<int64_t>(s.active_executions)));
  out.set("maxActiveExecutionsObserved", Json(static_cast<int64_t>(s.max_active_executions_observed)));
  out.set("loadAttempts", Json(static_cast<int64_t>(s.load_attempts)));
  out.set("poolHits", Json(static_cast<int64_t>(s.pool_hits)));
  out.set("singleFlightJoins", Json(static_cast<int64_t>(s.single_flight_joins)));
  out.set("loadFailures", Json(static_cast<int64_t>(s.load_failures)));
  out.set("pressureEvents", Json(static_cast<int64_t>(s.pressure_events)));
  out.set("budgetBytes", Json(static_cast<double>(s.budget_bytes)));
  out.set("accountedBytes", Json(static_cast<double>(s.accounted_bytes)));
  out.set("committedBytes", Json(static_cast<double>(s.committed_bytes)));
  out.set("pendingBytes", Json(static_cast<double>(s.pending_bytes)));
  out.set("modelReservedBytes", Json(static_cast<double>(s.model_reserved_bytes)));
  out.set("runtimeOverheadReservedBytes", Json(static_cast<double>(s.runtime_overhead_reserved_bytes)));
  out.set("workingSetReservedBytes", Json(static_cast<double>(s.working_set_reserved_bytes)));
  return out;
}

Json tensorSpecJson(const ef_tensor_desc_t &desc) {
  Json out = Json::object();
  out.set("dtype", Json(edgeflow::rnbridge::dtypeName(desc.dtype)));
  out.set("rank", Json(static_cast<int64_t>(desc.rank)));
  Json dims = Json::array();
  const uint32_t rank = std::min<uint32_t>(desc.rank, EF_MAX_TENSOR_RANK);
  for (uint32_t i = 0; i < rank; ++i) dims.push(Json(desc.shape[i]));
  out.set("dims", dims);
  return out;
}

struct ParsedTensorInput {
  ef_tensor_desc_t desc{};
  std::vector<uint8_t> bytes;

  explicit ParsedTensorInput(const Json &j) {
    std::memset(&desc, 0, sizeof desc);
    desc.struct_size = sizeof desc;
    desc.struct_version = EF_TENSOR_DESC_VERSION;
    desc.dtype = edgeflow::rnbridge::dtypeFromJson(j.require("dtype"));
    const auto &dims = j.arrayField("dims");
    if (dims.empty() || dims.size() > EF_MAX_TENSOR_RANK) throw edgeflow::rnbridge::JsonError("tensor: invalid dims");
    desc.rank = static_cast<uint32_t>(dims.size());
    for (size_t i = 0; i < dims.size(); ++i) desc.shape[i] = dims[i].asI64();
    bytes = edgeflow::rnbridge::fromBase64(j.require("dataBase64").asString(), "tensor.dataBase64");
    desc.data = bytes.empty() ? nullptr : bytes.data();
    desc.data_size = bytes.size();
  }
};

Json bufferResultJson(ef_buf_t *buffer) {
  const void *view = nullptr;
  size_t size = 0;
  const ef_status_t status = ef_buf_data(buffer, &view, &size);
  if (status != EF_OK) throw std::runtime_error("cannot read output buffer");
  Json out = Json::object();
  out.set("dataBase64", Json(edgeflow::rnbridge::toBase64(static_cast<const uint8_t *>(view), size)));
  out.set("byteLength", Json(static_cast<double>(size)));
  return out;
}

Json schedulerDecisionJson(const ef_scheduler_decision_t &d) {
  Json out = Json::object();
  out.set("outcome", Json(static_cast<int64_t>(d.outcome)));
  out.set("reason", Json(static_cast<int64_t>(d.reason)));
  out.set("taskId", Json(static_cast<double>(d.task_id)));
  out.set("sequence", Json(static_cast<double>(d.sequence)));
  out.set("enqueueNs", Json(static_cast<double>(d.enqueue_ns)));
  out.set("effectivePriority", Json(static_cast<int64_t>(d.effective_priority)));
  out.set("detail", Json(d.detail));
  return out;
}

Json taskStatusJson(const ef_scheduler_task_status_t &s) {
  Json out = Json::object();
  out.set("requestId", Json(s.request_id));
  out.set("taskClass", Json(static_cast<int64_t>(s.task_class)));
  out.set("priority", Json(static_cast<int64_t>(s.priority)));
  out.set("effectivePriorityAtDispatch", Json(static_cast<int64_t>(s.effective_priority_at_dispatch)));
  out.set("state", Json(static_cast<int64_t>(s.state)));
  out.set("resultStatus", Json(static_cast<int64_t>(s.result_status)));
  out.set("taskId", Json(static_cast<double>(s.task_id)));
  out.set("sequence", Json(static_cast<double>(s.sequence)));
  out.set("enqueueNs", Json(static_cast<double>(s.enqueue_ns)));
  out.set("startNs", Json(static_cast<double>(s.start_ns)));
  out.set("finishNs", Json(static_cast<double>(s.finish_ns)));
  out.set("queueWaitNs", Json(static_cast<double>(s.queue_wait_ns)));
  out.set("serviceNs", Json(static_cast<double>(s.service_ns)));
  out.set("cancelRequested", Json(s.cancel_requested != 0));
  out.set("reason", Json(s.reason));
  return out;
}

Json schedulerStatsJson(const ef_scheduler_stats_t &s) {
  Json out = Json::object();
  out.set("policyVersion", Json(static_cast<int64_t>(s.policy_version)));
  out.set("workerCount", Json(static_cast<int64_t>(s.worker_count)));
  out.set("queuedBackground", Json(static_cast<int64_t>(s.queued_background)));
  out.set("queuedInteractive", Json(static_cast<int64_t>(s.queued_interactive)));
  out.set("queuedSystem", Json(static_cast<int64_t>(s.queued_system)));
  out.set("queuedTotal", Json(static_cast<int64_t>(s.queued_total)));
  out.set("running", Json(static_cast<int64_t>(s.running)));
  out.set("maxRunningObserved", Json(static_cast<int64_t>(s.max_running_observed)));
  out.set("admittedTotal", Json(static_cast<int64_t>(s.admitted_total)));
  out.set("queuedOutcomeTotal", Json(static_cast<int64_t>(s.queued_outcome_total)));
  out.set("completedTotal", Json(static_cast<int64_t>(s.completed_total)));
  out.set("failedTotal", Json(static_cast<int64_t>(s.failed_total)));
  out.set("cancelledTotal", Json(static_cast<int64_t>(s.cancelled_total)));
  out.set("expiredRemovedTotal", Json(static_cast<int64_t>(s.expired_removed_total)));
  out.set("rejectedTotal", Json(static_cast<int64_t>(s.rejected_total)));
  out.set("queueFullRejects", Json(static_cast<int64_t>(s.queue_full_rejects)));
  out.set("deadlineRejects", Json(static_cast<int64_t>(s.deadline_rejects)));
  out.set("budgetRejects", Json(static_cast<int64_t>(s.budget_rejects)));
  out.set("oversizeRejects", Json(static_cast<int64_t>(s.oversize_rejects)));
  out.set("estimateRejects", Json(static_cast<int64_t>(s.estimate_rejects)));
  out.set("invalidRejects", Json(static_cast<int64_t>(s.invalid_rejects)));
  out.set("cancelRequestsTotal", Json(static_cast<int64_t>(s.cancel_requests_total)));
  out.set("cancelUnsupportedInflightTotal", Json(static_cast<int64_t>(s.cancel_unsupported_inflight_total)));
  out.set("maxQueueWaitNs", Json(static_cast<double>(s.max_queue_wait_ns)));
  out.set("maxServiceNs", Json(static_cast<double>(s.max_service_ns)));
  out.set("totalQueueWaitNs", Json(static_cast<double>(s.total_queue_wait_ns)));
  out.set("totalServiceNs", Json(static_cast<double>(s.total_service_ns)));
  return out;
}

}  // namespace

@interface EdgeFlowRuntimeModule : NSObject <RCTBridgeModule>
@end

@implementation EdgeFlowRuntimeModule

RCT_EXPORT_MODULE(EdgeFlowRuntime)

+ (BOOL)requiresMainQueueSetup {
  return NO;
}

- (dispatch_queue_t)methodQueue {
  return dispatch_queue_create("dev.edgeflow.runtime", DISPATCH_QUEUE_SERIAL);
}

// ---------------------------------------------------------------------------
// M4 — sessions and leases
// ---------------------------------------------------------------------------

RCT_EXPORT_METHOD(sessionManagerCreate:(NSString *)configJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const Json config = Json::parse(ToStd(configJson));
    const double registryHandle = config.require("registry").asNumber();
    ef_session_manager_config_t cfg;
    std::memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg;
    cfg.struct_version = EF_SESSION_MANAGER_CONFIG_VERSION;
    cfg.registry = HandleFrom<ef_model_registry_t>(registryHandle);
    cfg.max_sessions = config.u32("maxSessions", 4);
    cfg.max_active_leases_per_session = config.u32("maxActiveLeasesPerSession", 2);
    cfg.max_concurrent_executions = config.u32("maxConcurrentExecutions", 1);
    cfg.quarantine_failure_threshold = config.u32("quarantineFailureThreshold", 3);
    cfg.memory_budget_bytes = config.u64("memoryBudgetBytes", 0);
    cfg.safety_reserve_bytes = config.u64("safetyReserveBytes", 0);
    cfg.model_residency_estimate_bytes = config.u64("modelResidencyEstimateBytes", 0);
    cfg.runtime_overhead_estimate_bytes = config.u64("runtimeOverheadEstimateBytes", 0);
    cfg.working_set_estimate_bytes = config.u64("workingSetEstimateBytes", 0);
    cfg.flags = config.u32("flags", 0);
    ef_session_manager_t *manager = nullptr;
    const ef_status_t status = ef_session_manager_create(&cfg, &manager);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve(@(HandleTo(manager)));
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(sessionManagerDestroy:(double)manager
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  ef_session_manager_destroy(HandleFrom<ef_session_manager_t>(manager));
  resolve(nil);
}

RCT_EXPORT_METHOD(sessionManagerShutdown:(double)manager
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  const ef_status_t status = ef_session_manager_shutdown(HandleFrom<ef_session_manager_t>(manager));
  if (status != EF_OK) { RejectStatus(reject, status); return; }
  resolve(nil);
}

RCT_EXPORT_METHOD(sessionManagerApplyMemoryPressure:(double)manager
                  percentReduction:(double)percentReduction
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  const ef_status_t status = ef_session_manager_apply_memory_pressure(
      HandleFrom<ef_session_manager_t>(manager), (uint32_t)percentReduction);
  if (status != EF_OK) { RejectStatus(reject, status); return; }
  resolve(nil);
}

RCT_EXPORT_METHOD(sessionManagerGetStats:(double)manager
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_session_manager_stats_t stats;
    std::memset(&stats, 0, sizeof stats);
    stats.struct_size = sizeof stats;
    stats.struct_version = EF_SESSION_MANAGER_STATS_VERSION;
    const ef_status_t status = ef_session_manager_get_stats(HandleFrom<ef_session_manager_t>(manager), &stats);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve([NSString stringWithUTF8String:sessionStatsJson(stats).dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(sessionOpen:(double)manager
                  resolutionJson:(NSString *)resolutionJson
                  optionsJson:(NSString *)optionsJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    std::unique_ptr<ParsedResolution> resolution(new ParsedResolution(Json::parse(ToStd(resolutionJson))));
    const Json options = Json::parse(ToStd(optionsJson));
    std::deque<std::string> pool;
    pool.push_back(options.str("devicePlatform", ""));
    const std::string platform = pool.back();
    pool.push_back(options.str("executionConfig", ""));
    const std::string config = pool.back();
    pool.push_back(options.str("precision", ""));
    const std::string precision = pool.back();
    pool.push_back(options.str("backend", ""));
    const std::string backend = pool.back();
    ef_session_open_options_t opts;
    std::memset(&opts, 0, sizeof opts);
    opts.struct_size = sizeof opts;
    opts.struct_version = EF_SESSION_OPEN_OPTIONS_VERSION;
    opts.device_platform = platform.c_str();
    opts.execution_config = config.c_str();
    opts.precision = precision.c_str();
    opts.backend = backend.c_str();
    opts.flags = options.u32("flags", 0);
    ef_session_t *session = nullptr;
    const ef_status_t status = ef_session_open(HandleFrom<ef_session_manager_t>(manager), resolution->get(), &opts, &session);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve(@(HandleTo(session)));
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(sessionRelease:(double)session
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  const ef_status_t status = ef_session_release(HandleFrom<ef_session_t>(session));
  if (status != EF_OK) { RejectStatus(reject, status); return; }
  resolve(nil);
}

RCT_EXPORT_METHOD(sessionGetInfo:(double)session
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_session_info_t info;
    std::memset(&info, 0, sizeof info);
    info.struct_size = sizeof info;
    info.struct_version = EF_SESSION_INFO_VERSION;
    const ef_status_t status = ef_session_get_info(HandleFrom<ef_session_t>(session), &info);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve([NSString stringWithUTF8String:sessionInfoJson(info).dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(sessionInputSpec:(double)session
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_tensor_desc_t desc;
    std::memset(&desc, 0, sizeof desc);
    desc.struct_size = sizeof desc;
    desc.struct_version = EF_TENSOR_DESC_VERSION;
    const ef_status_t status = ef_session_input_spec(HandleFrom<ef_session_t>(session), &desc);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve([NSString stringWithUTF8String:tensorSpecJson(desc).dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(sessionOutputSpec:(double)session
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_tensor_desc_t desc;
    std::memset(&desc, 0, sizeof desc);
    desc.struct_size = sizeof desc;
    desc.struct_version = EF_TENSOR_DESC_VERSION;
    const ef_status_t status = ef_session_output_spec(HandleFrom<ef_session_t>(session), &desc);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve([NSString stringWithUTF8String:tensorSpecJson(desc).dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(sessionClose:(double)session
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  const ef_status_t status = ef_session_close(HandleFrom<ef_session_t>(session));
  if (status != EF_OK) { RejectStatus(reject, status); return; }
  resolve(nil);
}

RCT_EXPORT_METHOD(sessionQuarantine:(double)session
                  reason:(NSString *)reason
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  const std::string text = ToStd(reason);
  const ef_status_t status = ef_session_quarantine(HandleFrom<ef_session_t>(session), text.c_str());
  if (status != EF_OK) { RejectStatus(reject, status); return; }
  resolve(nil);
}

RCT_EXPORT_METHOD(sessionLeaseAcquire:(double)session
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  ef_session_lease_t *lease = nullptr;
  const ef_status_t status = ef_session_lease_acquire(HandleFrom<ef_session_t>(session), &lease);
  if (status != EF_OK) { RejectStatus(reject, status); return; }
  resolve(@(HandleTo(lease)));
}

RCT_EXPORT_METHOD(sessionLeaseRelease:(double)lease
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  const ef_status_t status = ef_session_lease_release(HandleFrom<ef_session_lease_t>(lease));
  if (status != EF_OK) { RejectStatus(reject, status); return; }
  resolve(nil);
}

RCT_EXPORT_METHOD(sessionLeaseExecute:(double)lease
                  inputJson:(NSString *)inputJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  ef_buf_t *buffer = nullptr;
  try {
    ParsedTensorInput input(Json::parse(ToStd(inputJson)));
    const ef_status_t status = ef_session_lease_execute(HandleFrom<ef_session_lease_t>(lease), &input.desc, &buffer);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    Json out = bufferResultJson(buffer);
    ef_buf_release(buffer);
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    if (buffer != nullptr) ef_buf_release(buffer);
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(sessionExecute:(double)session
                  inputJson:(NSString *)inputJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  ef_buf_t *buffer = nullptr;
  try {
    ParsedTensorInput input(Json::parse(ToStd(inputJson)));
    const ef_status_t status = ef_session_execute(HandleFrom<ef_session_t>(session), &input.desc, &buffer);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    Json out = bufferResultJson(buffer);
    ef_buf_release(buffer);
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    if (buffer != nullptr) ef_buf_release(buffer);
    RejectException(reject, e.what());
  }
}

// ---------------------------------------------------------------------------
// M5 — scheduler and admission
// ---------------------------------------------------------------------------

RCT_EXPORT_METHOD(schedulerCreate:(NSString *)configJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const Json config = Json::parse(ToStd(configJson));
    ef_scheduler_config_t cfg;
    std::memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg;
    cfg.struct_version = EF_SCHEDULER_CONFIG_VERSION;
    const Json *manager = config.find("sessionManager");
    cfg.session_manager = (manager != nullptr && manager->type() == Json::Type::Num)
        ? HandleFrom<ef_session_manager_t>(manager->asNumber()) : nullptr;
    cfg.worker_count = config.u32("workerCount", 1);
    cfg.queue_capacity_background = config.u32("queueCapacityBackground", 8);
    cfg.queue_capacity_interactive = config.u32("queueCapacityInteractive", 8);
    cfg.queue_capacity_system = config.u32("queueCapacitySystem", 4);
    cfg.aging_interval_ns = config.u64("agingIntervalNs", 1000000000ull);
    cfg.aging_boost_per_interval = config.u32("agingBoostPerInterval", 1);
    cfg.estimate_confidence_min = config.u32("estimateConfidenceMin", 50);
    cfg.policy_version = config.u32("policyVersion", EF_SCHEDULER_POLICY_VERSION);
    cfg.flags = config.u32("flags", 0);
    ef_scheduler_t *scheduler = nullptr;
    const ef_status_t status = ef_scheduler_create(&cfg, &scheduler);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve(@(HandleTo(scheduler)));
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(schedulerDestroy:(double)scheduler
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  ef_scheduler_destroy(HandleFrom<ef_scheduler_t>(scheduler));
  resolve(nil);
}

RCT_EXPORT_METHOD(schedulerSubmit:(double)scheduler
                  descriptorJson:(NSString *)descriptorJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const Json desc = Json::parse(ToStd(descriptorJson));
    std::deque<std::string> pool;
    pool.push_back(desc.str("requestId", ""));
    ef_scheduler_task_desc_t task;
    std::memset(&task, 0, sizeof task);
    task.struct_size = sizeof task;
    task.struct_version = EF_SCHEDULER_TASK_DESC_VERSION;
    edgeflow::rnbridge::copyFixed(task.request_id, sizeof task.request_id, pool.back());
    task.task_class = static_cast<ef_task_class_t>(desc.i64("taskClass", 2));
    task.priority = static_cast<int32_t>(desc.i64("priority", 0));
    task.deadline_offset_ns = desc.u64("deadlineOffsetNs", 0);
    task.service_estimate_ns = desc.u64("serviceEstimateNs", 0);
    task.estimate_confidence = desc.u32("estimateConfidence", 0);
    task.resource_bytes = desc.u64("resourceBytes", 0);
    const Json *mode = desc.find("policyMode");
    if (mode != nullptr && mode->type() == Json::Type::Str) {
      const std::string text = mode->asString();
      task.policy_mode = text == "strict" ? EF_TASK_POLICY_STRICT : EF_TASK_POLICY_BEST_EFFORT;
    } else {
      task.policy_mode = static_cast<ef_task_policy_mode_t>(desc.i64("policyMode", EF_TASK_POLICY_BEST_EFFORT));
    }
    const Json *session = desc.find("session");
    if (session != nullptr && session->type() == Json::Type::Num) {
      task.session = HandleFrom<ef_session_t>(session->asNumber());
      const Json *input = desc.find("input");
      if (input == nullptr || !input->isObj()) throw edgeflow::rnbridge::JsonError("scheduler task: input is required with a session");
      std::unique_ptr<ParsedTensorInput> parsed(new ParsedTensorInput(*input));
      task.input = &parsed->desc;
      task.flags = desc.u32("flags", 0);
      ef_scheduler_task_t *outTask = nullptr;
      ef_scheduler_decision_t decision;
      std::memset(&decision, 0, sizeof decision);
      decision.struct_size = sizeof decision;
      decision.struct_version = EF_SCHEDULER_DECISION_VERSION;
      const ef_status_t status = ef_scheduler_submit(HandleFrom<ef_scheduler_t>(scheduler), &task, &outTask, &decision);
      Json out = Json::object();
      out.set("decision", schedulerDecisionJson(decision));
      if (status == EF_OK) {
        out.set("accepted", Json(true));
        out.set("task", Json(HandleTo(outTask)));
      } else if (decision.outcome != 0) {
        out.set("accepted", Json(false));
        out.set("task", Json(0.0));
        out.set("status", Json(static_cast<int64_t>(status)));
      } else {
        RejectStatus(reject, status);
        return;
      }
      resolve([NSString stringWithUTF8String:out.dump().c_str()]);
      return;
    }
    task.session = nullptr;
    task.input = nullptr;
    task.flags = desc.u32("flags", 0);
    ef_scheduler_task_t *outTask = nullptr;
    ef_scheduler_decision_t decision;
    std::memset(&decision, 0, sizeof decision);
    decision.struct_size = sizeof decision;
    decision.struct_version = EF_SCHEDULER_DECISION_VERSION;
    const ef_status_t status = ef_scheduler_submit(HandleFrom<ef_scheduler_t>(scheduler), &task, &outTask, &decision);
    Json out = Json::object();
    out.set("decision", schedulerDecisionJson(decision));
    if (status == EF_OK) {
      out.set("accepted", Json(true));
      out.set("task", Json(HandleTo(outTask)));
    } else if (decision.outcome != 0) {
      out.set("accepted", Json(false));
      out.set("task", Json(0.0));
      out.set("status", Json(static_cast<int64_t>(status)));
    } else {
      RejectStatus(reject, status);
      return;
    }
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(schedulerCancel:(double)task
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  const ef_status_t status = ef_scheduler_cancel(HandleFrom<ef_scheduler_task_t>(task));
  if (status != EF_OK) { RejectStatus(reject, status); return; }
  resolve(nil);
}

RCT_EXPORT_METHOD(schedulerTaskWait:(double)task
                  timeoutNs:(double)timeoutNs
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_scheduler_task_status_t status;
    std::memset(&status, 0, sizeof status);
    status.struct_size = sizeof status;
    status.struct_version = EF_SCHEDULER_TASK_STATUS_VERSION;
    const ef_status_t result = ef_scheduler_task_wait(
        HandleFrom<ef_scheduler_task_t>(task), timeoutNs > 0 ? (uint64_t)timeoutNs : 0, &status);
    if (result != EF_OK && result != EF_TIMEOUT) { RejectStatus(reject, result); return; }
    Json out = Json::object();
    out.set("timedOut", Json(result == EF_TIMEOUT));
    out.set("status", taskStatusJson(status));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(schedulerTaskStatus:(double)task
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_scheduler_task_status_t status;
    std::memset(&status, 0, sizeof status);
    status.struct_size = sizeof status;
    status.struct_version = EF_SCHEDULER_TASK_STATUS_VERSION;
    const ef_status_t result = ef_scheduler_task_status(HandleFrom<ef_scheduler_task_t>(task), &status);
    if (result != EF_OK) { RejectStatus(reject, result); return; }
    resolve([NSString stringWithUTF8String:taskStatusJson(status).dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(schedulerTaskTakeOutput:(double)task
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  ef_buf_t *buffer = nullptr;
  const ef_status_t status = ef_scheduler_task_take_output(HandleFrom<ef_scheduler_task_t>(task), &buffer);
  if (status == EF_NOT_FOUND) {
    resolve(nil);
    return;
  }
  if (status != EF_OK) { RejectStatus(reject, status); return; }
  try {
    Json out = bufferResultJson(buffer);
    ef_buf_release(buffer);
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    ef_buf_release(buffer);
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(schedulerTaskRelease:(double)task
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  const ef_status_t status = ef_scheduler_task_release(HandleFrom<ef_scheduler_task_t>(task));
  if (status != EF_OK) { RejectStatus(reject, status); return; }
  resolve(nil);
}

RCT_EXPORT_METHOD(schedulerGetStats:(double)scheduler
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_scheduler_stats_t stats;
    std::memset(&stats, 0, sizeof stats);
    stats.struct_size = sizeof stats;
    stats.struct_version = EF_SCHEDULER_STATS_VERSION;
    const ef_status_t status = ef_scheduler_get_stats(HandleFrom<ef_scheduler_t>(scheduler), &stats);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve([NSString stringWithUTF8String:schedulerStatsJson(stats).dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

@end
