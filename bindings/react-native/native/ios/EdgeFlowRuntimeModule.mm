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
using edgeflow::rnbridge::ParsedRuntimeCapabilities;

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

Json pipelineDiagnosticJson(const ef_pipeline_diagnostic_t &d) {
  Json out = Json::object();
  out.set("status", Json(static_cast<int64_t>(d.status)));
  out.set("code", Json(static_cast<int64_t>(d.code)));
  out.set("nodeId", Json(static_cast<int64_t>(d.node_id)));
  out.set("message", Json(d.message));
  out.set("cycleWitness", Json(d.cycle_witness));
  return out;
}

ef_pipeline_failure_policy_t failurePolicyFromJson(const Json &node, const std::string &key, ef_pipeline_failure_policy_t fallback) {
  const Json *v = node.find(key);
  if (v == nullptr || v->type() == Json::Type::Null) return fallback;
  if (v->type() == Json::Type::Num) return static_cast<ef_pipeline_failure_policy_t>(v->asI64());
  const std::string text = v->asString();
  if (text == "fail_fast") return EF_PIPELINE_FAILURE_FAIL_FAST;
  if (text == "allow_independent") return EF_PIPELINE_FAILURE_ALLOW_INDEPENDENT;
  if (text == "tolerate") return EF_PIPELINE_FAILURE_TOLERATE;
  if (text == "inherit") return EF_PIPELINE_FAILURE_INHERIT;
  throw edgeflow::rnbridge::JsonError("pipeline: unknown failurePolicy '" + text + "'");
}

ef_pipeline_node_kind_t nodeKindFromJson(const Json &v) {
  if (v.type() == Json::Type::Num) return static_cast<ef_pipeline_node_kind_t>(v.asI64());
  const std::string text = v.asString();
  if (text == "model") return EF_PIPELINE_NODE_MODEL;
  if (text == "op") return EF_PIPELINE_NODE_OP;
  if (text == "aggregate") return EF_PIPELINE_NODE_AGGREGATE;
  throw edgeflow::rnbridge::JsonError("pipeline: unknown node kind '" + text + "'");
}

ef_pipeline_edge_kind_t edgeKindFromJson(const Json &v) {
  if (v.type() == Json::Type::Num) return static_cast<ef_pipeline_edge_kind_t>(v.asI64());
  return v.asString() == "condition" ? EF_PIPELINE_EDGE_CONDITION : EF_PIPELINE_EDGE_DATA;
}

ef_pipeline_condition_t conditionFromJson(const Json &v) {
  if (v.type() == Json::Type::Num) return static_cast<ef_pipeline_condition_t>(v.asI64());
  const std::string text = v.asString();
  if (text == "true") return EF_PIPELINE_CONDITION_TRUE;
  if (text == "false") return EF_PIPELINE_CONDITION_FALSE;
  return EF_PIPELINE_CONDITION_ALWAYS;
}

// Owns every array/string the M6 descriptor and compile inputs point into.
struct ParsedPipelineCompile {
  std::deque<std::string> strings;
  std::deque<std::vector<ef_pipeline_port_t>> portsPerNode;
  std::vector<ef_pipeline_node_t> nodes;
  std::vector<ef_pipeline_edge_t> edges;
  std::vector<ef_pipeline_graph_output_t> outputs;
  std::vector<uint8_t> metadata;
  ef_pipeline_descriptor_t descriptor{};

  std::vector<ef_pipeline_model_fact_t> facts;
  std::unique_ptr<ParsedRuntimeCapabilities> capabilities;
  ef_pipeline_compile_inputs_t inputs{};

  ParsedPipelineCompile(const Json &graph, const Json &compileInputs) {
    std::memset(&descriptor, 0, sizeof descriptor);
    descriptor.struct_size = sizeof descriptor;
    descriptor.struct_version = EF_PIPELINE_DESCRIPTOR_VERSION;
    edgeflow::rnbridge::copyFixed(descriptor.pipeline_id, sizeof descriptor.pipeline_id, graph.require("pipelineId").asString());
    descriptor.pipeline_version = graph.u64("pipelineVersion", 1);
    descriptor.schema_version = graph.u32("schemaVersion", EF_PIPELINE_SCHEMA_VERSION);
    descriptor.failure_policy = failurePolicyFromJson(graph, "failurePolicy", EF_PIPELINE_FAILURE_FAIL_FAST);
    descriptor.flags = graph.u32("flags", 0);

    const auto &nodeJson = graph.arrayField("nodes");
    if (nodeJson.size() > EF_PIPELINE_MAX_NODES) throw edgeflow::rnbridge::JsonError("pipeline: too many nodes");
    nodes.resize(nodeJson.size());
    for (size_t i = 0; i < nodeJson.size(); ++i) {
      const Json &src = nodeJson[i];
      ef_pipeline_node_t &dst = nodes[i];
      std::memset(&dst, 0, sizeof dst);
      dst.struct_size = sizeof dst;
      dst.struct_version = EF_PIPELINE_NODE_VERSION;
      dst.node_id = src.u32("nodeId", 0);
      edgeflow::rnbridge::copyFixed(dst.name, sizeof dst.name, src.str("name", ""));
      dst.kind = nodeKindFromJson(src.require("kind"));
      dst.failure_policy = failurePolicyFromJson(src, "failurePolicy", EF_PIPELINE_FAILURE_INHERIT);
      dst.aggregation_policy = static_cast<ef_pipeline_aggregation_policy_t>(src.i64("aggregationPolicy", 0));
      dst.task_class = static_cast<ef_task_class_t>(src.i64("taskClass", EF_TASK_CLASS_INTERACTIVE));
      dst.priority = static_cast<int32_t>(src.i64("priority", 0));
      dst.deadline_offset_ns = src.u64("deadlineOffsetNs", 0);
      dst.resource_estimate_bytes = src.u64("resourceEstimateBytes", 0);
      edgeflow::rnbridge::copyFixed(dst.model_id, sizeof dst.model_id, src.str("modelId", ""));
      dst.model_version = src.u64("modelVersion", 0);
      edgeflow::rnbridge::copyFixed(dst.variant, sizeof dst.variant, src.str("variant", ""));
      edgeflow::rnbridge::copyFixed(dst.manifest_digest, sizeof dst.manifest_digest, src.str("manifestDigest", ""));
      edgeflow::rnbridge::copyFixed(dst.op_name, sizeof dst.op_name, src.str("opName", ""));
      const auto &params = src.arrayField("params");
      if (params.size() > EF_PIPELINE_MAX_PARAMS) throw edgeflow::rnbridge::JsonError("pipeline: too many params");
      for (size_t p = 0; p < params.size(); ++p) dst.params[p] = static_cast<float>(params[p].asNumber());
      dst.param_count = static_cast<uint32_t>(params.size());
      dst.flags = src.u32("flags", 0);

      portsPerNode.emplace_back();
      auto &ports = portsPerNode.back();
      const auto &portJson = src.arrayField("ports");
      if (portJson.size() > EF_PIPELINE_MAX_PORTS_PER_NODE) throw edgeflow::rnbridge::JsonError("pipeline: too many ports");
      ports.resize(portJson.size());
      for (size_t q = 0; q < portJson.size(); ++q) {
        const Json &ps = portJson[q];
        ef_pipeline_port_t &pd = ports[q];
        std::memset(&pd, 0, sizeof pd);
        pd.struct_size = sizeof pd;
        pd.struct_version = EF_PIPELINE_PORT_VERSION;
        edgeflow::rnbridge::copyFixed(pd.port_id, sizeof pd.port_id, ps.require("portId").asString());
        pd.direction = ps.u32("direction", 1);
        pd.dtype = edgeflow::rnbridge::dtypeFromJson(ps.require("dtype"));
        const auto &dims = ps.arrayField("dims");
        if (dims.empty() || dims.size() > EF_MAX_TENSOR_RANK) throw edgeflow::rnbridge::JsonError("pipeline: invalid port dims");
        pd.rank = static_cast<uint32_t>(dims.size());
        for (size_t d = 0; d < dims.size(); ++d) pd.dims[d] = static_cast<uint64_t>(dims[d].asI64());
        pd.flags = ps.u32("flags", 0);
      }
      dst.ports = ports.empty() ? nullptr : ports.data();
      dst.port_count = static_cast<uint32_t>(ports.size());
    }
    descriptor.nodes = nodes.empty() ? nullptr : nodes.data();
    descriptor.node_count = static_cast<uint32_t>(nodes.size());

    const auto &edgeJson = graph.arrayField("edges");
    if (edgeJson.size() > EF_PIPELINE_MAX_EDGES) throw edgeflow::rnbridge::JsonError("pipeline: too many edges");
    edges.resize(edgeJson.size());
    for (size_t i = 0; i < edgeJson.size(); ++i) {
      const Json &src = edgeJson[i];
      ef_pipeline_edge_t &dst = edges[i];
      std::memset(&dst, 0, sizeof dst);
      dst.struct_size = sizeof dst;
      dst.struct_version = EF_PIPELINE_EDGE_VERSION;
      dst.from_node = src.u32("fromNode", 0);
      edgeflow::rnbridge::copyFixed(dst.from_port, sizeof dst.from_port, src.str("fromPort", ""));
      dst.to_node = src.u32("toNode", 0);
      edgeflow::rnbridge::copyFixed(dst.to_port, sizeof dst.to_port, src.str("toPort", ""));
      dst.kind = edgeKindFromJson(src.find("kind") != nullptr ? src.require("kind") : Json("data"));
      dst.condition = conditionFromJson(src.find("condition") != nullptr ? src.require("condition") : Json("always"));
      dst.flags = src.u32("flags", 0);
    }
    descriptor.edges = edges.empty() ? nullptr : edges.data();
    descriptor.edge_count = static_cast<uint32_t>(edges.size());

    const auto &outJson = graph.arrayField("outputs");
    if (outJson.size() > EF_PIPELINE_MAX_OUTPUTS) throw edgeflow::rnbridge::JsonError("pipeline: too many outputs");
    outputs.resize(outJson.size());
    for (size_t i = 0; i < outJson.size(); ++i) {
      const Json &src = outJson[i];
      ef_pipeline_graph_output_t &dst = outputs[i];
      std::memset(&dst, 0, sizeof dst);
      dst.struct_size = sizeof dst;
      dst.struct_version = EF_PIPELINE_OUTPUT_VERSION;
      dst.node_id = src.u32("nodeId", 0);
      edgeflow::rnbridge::copyFixed(dst.port_id, sizeof dst.port_id, src.require("portId").asString());
      dst.flags = src.u32("flags", 0);
    }
    descriptor.outputs = outputs.empty() ? nullptr : outputs.data();
    descriptor.output_count = static_cast<uint32_t>(outputs.size());

    const std::string metaBase64 = graph.str("metadataBase64", "");
    if (!metaBase64.empty()) {
      metadata = edgeflow::rnbridge::fromBase64(metaBase64, "pipeline.metadata");
      if (metadata.size() > EF_PIPELINE_MAX_METADATA_BYTES) throw edgeflow::rnbridge::JsonError("pipeline: metadata too large");
      descriptor.metadata = metadata.data();
      descriptor.metadata_size = metadata.size();
    }

    std::memset(&inputs, 0, sizeof inputs);
    inputs.struct_size = sizeof inputs;
    inputs.struct_version = EF_PIPELINE_COMPILE_INPUTS_VERSION;
    const Json *caps = compileInputs.find("capabilities");
    if (caps != nullptr && caps->isObj()) capabilities.reset(new ParsedRuntimeCapabilities(*caps));
    const auto &factJson = compileInputs.arrayField("modelFacts");
    for (const Json &src : factJson) {
      ef_pipeline_model_fact_t fact;
      std::memset(&fact, 0, sizeof fact);
      fact.struct_size = sizeof fact;
      fact.struct_version = EF_PIPELINE_MODEL_FACT_VERSION;
      edgeflow::rnbridge::copyFixed(fact.model_id, sizeof fact.model_id, src.require("modelId").asString());
      fact.model_version = src.i64("modelVersion", 0);
      edgeflow::rnbridge::copyFixed(fact.variant, sizeof fact.variant, src.str("variant", ""));
      edgeflow::rnbridge::copyFixed(fact.manifest_digest, sizeof fact.manifest_digest, src.require("manifestDigest").asString());
      edgeflow::rnbridge::copyFixed(fact.runtime_id, sizeof fact.runtime_id, src.str("runtimeId", ""));
      edgeflow::rnbridge::copyFixed(fact.runtime_version, sizeof fact.runtime_version, src.str("runtimeVersion", ""));
      edgeflow::rnbridge::copyFixed(fact.runtime_build_id, sizeof fact.runtime_build_id, src.str("runtimeBuildId", ""));
      edgeflow::rnbridge::copyFixed(fact.capability_snapshot_key, sizeof fact.capability_snapshot_key, src.str("capabilitySnapshotKey", ""));
      fact.trusted = src.boolean("trusted", false) ? 1u : 0u;
      fact.compatible = src.boolean("compatible", false) ? 1u : 0u;
      fact.stale = src.boolean("stale", false) ? 1u : 0u;
      fact.flags = src.u32("flags", 0);
      facts.push_back(fact);
    }
    inputs.capabilities = capabilities ? capabilities->get() : nullptr;
    inputs.model_facts = facts.empty() ? nullptr : facts.data();
    inputs.model_fact_count = static_cast<uint32_t>(facts.size());
    inputs.resource_limit_bytes = compileInputs.u64("resourceLimitBytes", 0);
    inputs.flags = compileInputs.u32("flags", 0);
  }
};

struct OutputPayload {
  std::string dataBase64;
  size_t byteLength = 0;
};

Json pipelineResultJson(const ef_pipeline_result_t &r, const std::vector<OutputPayload> &outputs) {
  Json out = Json::object();
  out.set("runStatus", Json(static_cast<int64_t>(r.run_status)));
  out.set("resultStatus", Json(static_cast<int64_t>(r.result_status)));
  out.set("planDigest", Json(r.plan_digest));
  out.set("reason", Json(r.reason));
  Json statuses = Json::array();
  const uint32_t count = std::min(r.node_status_count, r.node_status_capacity);
  for (uint32_t i = 0; i < count; ++i) {
    const ef_pipeline_node_status_t &s = r.node_statuses[i];
    Json js = Json::object();
    js.set("nodeId", Json(static_cast<int64_t>(s.node_id)));
    js.set("state", Json(static_cast<int64_t>(s.state)));
    js.set("resultStatus", Json(static_cast<int64_t>(s.result_status)));
    js.set("reason", Json(s.reason));
    js.set("queueWaitNs", Json(static_cast<double>(s.queue_wait_ns)));
    js.set("serviceNs", Json(static_cast<double>(s.service_ns)));
    js.set("submitOrder", Json(static_cast<int64_t>(s.submit_order)));
    js.set("completionOrder", Json(static_cast<int64_t>(s.completion_order)));
    statuses.push(js);
  }
  out.set("nodeStatuses", statuses);
  Json outArray = Json::array();
  for (const auto &item : outputs) {
    Json js = Json::object();
    js.set("dataBase64", Json(item.dataBase64));
    js.set("byteLength", Json(static_cast<double>(item.byteLength)));
    outArray.push(js);
  }
  out.set("outputs", outArray);
  return out;
}

Json telemetryEventJson(const ef_telemetry_event_t &e) {
  Json out = Json::object();
  out.set("eventCode", Json(static_cast<int64_t>(e.event_code)));
  out.set("flags", Json(static_cast<int64_t>(e.flags)));
  out.set("timestampMonotonicNs", Json(static_cast<double>(e.timestamp_monotonic_ns)));
  out.set("wallClockUnixNs", Json(static_cast<double>(e.wall_clock_unix_ns)));
  out.set("traceId", Json(static_cast<double>(e.trace_id)));
  out.set("spanId", Json(static_cast<double>(e.span_id)));
  out.set("parentSpanId", Json(static_cast<double>(e.parent_span_id)));
  out.set("runId", Json(static_cast<double>(e.run_id)));
  out.set("nodeId", Json(static_cast<double>(e.node_id)));
  out.set("taskId", Json(static_cast<double>(e.task_id)));
  out.set("sessionId", Json(static_cast<double>(e.session_id)));
  out.set("queueWaitNs", Json(static_cast<double>(e.queue_wait_ns)));
  out.set("serviceNs", Json(static_cast<double>(e.service_ns)));
  out.set("durationNs", Json(static_cast<double>(e.duration_ns)));
  out.set("loadNs", Json(static_cast<double>(e.load_ns)));
  out.set("resourceEstimateBytes", Json(static_cast<double>(e.resource_estimate_bytes)));
  out.set("resourceProvenance", Json(static_cast<int64_t>(e.resource_provenance)));
  out.set("backendObserved", Json(static_cast<int64_t>(e.backend_observed)));
  out.set("status", Json(static_cast<int64_t>(e.status)));
  out.set("reasonCode", Json(static_cast<int64_t>(e.reason_code)));
  out.set("nodeState", Json(static_cast<int64_t>(e.node_state)));
  out.set("runStatus", Json(static_cast<int64_t>(e.run_status)));
  out.set("admissionOutcome", Json(static_cast<int64_t>(e.admission_outcome)));
  out.set("taskClass", Json(static_cast<int64_t>(e.task_class)));
  out.set("priority", Json(static_cast<int64_t>(e.priority)));
  out.set("outputDtype", Json(edgeflow::rnbridge::dtypeName(e.output_dtype)));
  Json dims = Json::array();
  const uint32_t rank = std::min<uint32_t>(e.output_rank, EF_MAX_TENSOR_RANK);
  for (uint32_t i = 0; i < rank; ++i) dims.push(Json(static_cast<double>(e.output_dims[i])));
  out.set("outputDims", dims);
  out.set("modelDigest", Json(e.model_digest));
  out.set("runtimeId", Json(e.runtime_id));
  out.set("runtimeBuild", Json(e.runtime_build));
  return out;
}

void parseTelemetryEvent(const Json &j, ef_telemetry_event_t *e) {
  std::memset(e, 0, sizeof *e);
  e->struct_size = sizeof *e;
  e->struct_version = EF_TELEMETRY_EVENT_VERSION;
  e->event_code = static_cast<ef_telemetry_event_code_t>(j.i64("eventCode", 0));
  e->flags = j.u32("flags", 0);
  e->timestamp_monotonic_ns = j.u64("timestampMonotonicNs", 0);
  e->wall_clock_unix_ns = j.u64("wallClockUnixNs", 0);
  e->trace_id = j.u64("traceId", 0);
  e->span_id = j.u64("spanId", 0);
  e->parent_span_id = j.u64("parentSpanId", 0);
  e->run_id = j.u64("runId", 0);
  e->node_id = j.u64("nodeId", 0);
  e->task_id = j.u64("taskId", 0);
  e->session_id = j.u64("sessionId", 0);
  e->queue_wait_ns = j.u64("queueWaitNs", 0);
  e->service_ns = j.u64("serviceNs", 0);
  e->duration_ns = j.u64("durationNs", 0);
  e->load_ns = j.u64("loadNs", 0);
  e->resource_estimate_bytes = j.u64("resourceEstimateBytes", 0);
  e->resource_provenance = static_cast<ef_telemetry_provenance_t>(j.i64("resourceProvenance", 0));
  e->backend_observed = static_cast<ef_telemetry_backend_t>(j.i64("backendObserved", 0));
  e->status = static_cast<ef_status_t>(j.i64("status", 0));
  e->reason_code = static_cast<ef_telemetry_reason_code_t>(j.i64("reasonCode", 0));
  e->node_state = j.u32("nodeState", 0);
  e->run_status = j.u32("runStatus", 0);
  e->admission_outcome = j.u32("admissionOutcome", 0);
  e->task_class = j.u32("taskClass", 0);
  e->priority = static_cast<int32_t>(j.i64("priority", 0));
  const Json *dtype = j.find("outputDtype");
  if (dtype != nullptr && !dtype->isNull() && dtype->type() == Json::Type::Str) {
    e->output_dtype = edgeflow::rnbridge::dtypeFromJson(*dtype);
  } else {
    e->output_dtype = EF_DTYPE_UNKNOWN;
  }
  const auto &dims = j.arrayField("outputDims");
  if (dims.size() > EF_MAX_TENSOR_RANK) throw edgeflow::rnbridge::JsonError("telemetry event: outputDims too long");
  e->output_rank = static_cast<uint32_t>(dims.size());
  for (size_t i = 0; i < dims.size(); ++i) e->output_dims[i] = static_cast<uint64_t>(dims[i].asI64());
  edgeflow::rnbridge::copyFixed(e->model_digest, sizeof e->model_digest, j.str("modelDigest", ""));
  edgeflow::rnbridge::copyFixed(e->runtime_id, sizeof e->runtime_id, j.str("runtimeId", ""));
  edgeflow::rnbridge::copyFixed(e->runtime_build, sizeof e->runtime_build, j.str("runtimeBuild", ""));
}

Json latencySummaryJson(const ef_telemetry_latency_summary_t &s) {
  Json out = Json::object();
  out.set("sampleCount", Json(static_cast<int64_t>(s.sample_count)));
  out.set("droppedSampleCount", Json(static_cast<int64_t>(s.dropped_sample_count)));
  out.set("overflowCount", Json(static_cast<int64_t>(s.overflow_count)));
  out.set("smallSampleWarning", Json(s.small_sample_warning != 0));
  out.set("provenance", Json(static_cast<int64_t>(s.provenance)));
  out.set("flags", Json(static_cast<int64_t>(s.flags)));
  out.set("minNs", Json(static_cast<double>(s.min_ns)));
  out.set("maxNs", Json(static_cast<double>(s.max_ns)));
  out.set("totalNs", Json(static_cast<double>(s.total_ns)));
  Json bounds = Json::array();
  Json counts = Json::array();
  for (uint32_t i = 0; i < EF_TELEMETRY_HISTOGRAM_BUCKETS; ++i) {
    bounds.push(Json(static_cast<double>(s.bucket_upper_ns[i])));
    counts.push(Json(static_cast<double>(s.bucket_counts[i])));
  }
  out.set("bucketUpperNs", bounds);
  out.set("bucketCounts", counts);
  out.set("p50UpperNs", Json(static_cast<double>(s.p50_upper_ns)));
  out.set("p95UpperNs", Json(static_cast<double>(s.p95_upper_ns)));
  return out;
}

Json telemetryReportJson(const ef_telemetry_report_t &r) {
  Json out = Json::object();
  out.set("schemaVersion", Json(static_cast<int64_t>(r.schema_version)));
  out.set("policyVersion", Json(static_cast<int64_t>(r.policy_version)));
  out.set("configVersion", Json(static_cast<int64_t>(r.config_version)));
  out.set("enabled", Json(r.enabled != 0));
  out.set("exportEnabled", Json(r.export_enabled != 0));
  out.set("flags", Json(static_cast<int64_t>(r.flags)));
  Json counts = Json::array();
  for (uint32_t i = 0; i < EF_TELEMETRY_EVENT_CODE_COUNT; ++i) counts.push(Json(static_cast<double>(r.event_counts[i])));
  out.set("eventCounts", counts);
  auto num = [&](const char *key, uint32_t value) { out.set(key, Json(static_cast<int64_t>(value))); };
  num("recordsCapacity", r.records_capacity);
  num("recordsStored", r.records_stored);
  num("eventsSeen", r.events_seen);
  num("eventsAccepted", r.events_accepted);
  num("eventsDroppedInvalid", r.events_dropped_invalid);
  num("eventsDroppedOverflow", r.events_dropped_overflow);
  num("eventsDroppedSampled", r.events_dropped_sampled);
  num("exportRejectedInvalid", r.export_rejected_invalid);
  num("exportBatches", r.export_batches);
  num("exportRecords", r.export_records);
  num("exportRateLimitedCount", r.export_rate_limited_count);
  num("exportMissedRecords", r.export_missed_records);
  out.set("exportBytes", Json(static_cast<double>(r.export_bytes)));
  num("runsStarted", r.runs_started);
  num("runsCompleted", r.runs_completed);
  num("runsPartial", r.runs_partial);
  num("runsFailed", r.runs_failed);
  num("runsCancelled", r.runs_cancelled);
  num("runsSkipped", r.runs_skipped);
  num("nodesStarted", r.nodes_started);
  num("nodesSucceeded", r.nodes_succeeded);
  num("nodesFailed", r.nodes_failed);
  num("nodesCancelled", r.nodes_cancelled);
  num("nodesSkipped", r.nodes_skipped);
  num("admissionTotal", r.admission_total);
  num("admissionAdmit", r.admission_admit);
  num("admissionQueue", r.admission_queue);
  num("admissionReject", r.admission_reject);
  num("tasksStarted", r.tasks_started);
  num("tasksCompleted", r.tasks_completed);
  num("tasksFailed", r.tasks_failed);
  num("tasksCancelled", r.tasks_cancelled);
  num("sessionOpens", r.session_opens);
  num("sessionExecutions", r.session_executions);
  num("sessionEvictions", r.session_evictions);
  num("sessionClosures", r.session_closures);
  num("sessionQuarantines", r.session_quarantines);
  num("backendObservedUnknown", r.backend_observed_unknown);
  num("backendObservedKnown", r.backend_observed_known);
  num("lastBackendObserved", r.last_backend_observed);
  num("memoryProvenance", r.memory_provenance);
  num("lastAdmissionOutcome", r.last_admission_outcome);
  num("lastAdmissionReason", r.last_admission_reason);
  num("lastFailureReason", r.last_failure_reason);
  num("lastReasonCode", r.last_reason_code);
  out.set("lastStatus", Json(static_cast<int64_t>(r.last_status)));
  out.set("resourceEstimateTotalBytes", Json(static_cast<double>(r.resource_estimate_total_bytes)));
  out.set("queueWait", latencySummaryJson(r.queue_wait));
  out.set("serviceCold", latencySummaryJson(r.service_cold));
  out.set("serviceWarm", latencySummaryJson(r.service_warm));
  out.set("sessionLoad", latencySummaryJson(r.session_load));
  out.set("pipelineLatency", latencySummaryJson(r.pipeline_latency));
  return out;
}

Json telemetryInspectorJson(const ef_telemetry_inspector_t &s) {
  Json out = Json::object();
  out.set("schemaVersion", Json(static_cast<int64_t>(s.schema_version)));
  out.set("policyVersion", Json(static_cast<int64_t>(s.policy_version)));
  out.set("configVersion", Json(static_cast<int64_t>(s.config_version)));
  out.set("enabled", Json(s.enabled != 0));
  out.set("exportEnabled", Json(s.export_enabled != 0));
  out.set("flags", Json(static_cast<int64_t>(s.flags)));
  auto num = [&](const char *key, uint32_t value) { out.set(key, Json(static_cast<int64_t>(value))); };
  num("capacity", s.capacity);
  num("stored", s.stored);
  num("eventsSeen", s.events_seen);
  num("eventsAccepted", s.events_accepted);
  num("droppedInvalid", s.dropped_invalid);
  num("droppedOverflow", s.dropped_overflow);
  num("droppedSampled", s.dropped_sampled);
  num("partialEvidence", s.partial_evidence);
  num("latestEventCode", s.latest_event_code);
  out.set("latestRunId", Json(static_cast<double>(s.latest_run_id)));
  out.set("latestTraceId", Json(static_cast<double>(s.latest_trace_id)));
  num("lastAdmissionOutcome", s.last_admission_outcome);
  num("lastAdmissionReason", s.last_admission_reason);
  num("lastFailureReason", s.last_failure_reason);
  num("lastReasonCode", s.last_reason_code);
  out.set("lastStatus", Json(static_cast<int64_t>(s.last_status)));
  num("lastBackendObserved", s.last_backend_observed);
  num("backendObservedUnknown", s.backend_observed_unknown);
  num("backendObservedKnown", s.backend_observed_known);
  num("memoryProvenance", s.memory_provenance);
  out.set("resourceEstimateTotalBytes", Json(static_cast<double>(s.resource_estimate_total_bytes)));
  num("runsCompleted", s.runs_completed);
  num("runsPartial", s.runs_partial);
  num("runsFailed", s.runs_failed);
  num("runsCancelled", s.runs_cancelled);
  num("runsSkipped", s.runs_skipped);
  num("nodesSucceeded", s.nodes_succeeded);
  num("nodesFailed", s.nodes_failed);
  num("nodesCancelled", s.nodes_cancelled);
  num("nodesSkipped", s.nodes_skipped);
  num("sessionEvictions", s.session_evictions);
  num("sessionQuarantines", s.session_quarantines);
  num("exportRecords", s.export_records);
  num("exportRateLimitedCount", s.export_rate_limited_count);
  num("exportRejectedInvalid", s.export_rejected_invalid);
  return out;
}

// --- M8 helpers: contracts, operations, predictor registry -------------------

const char *layoutName(uint32_t v) {
  switch (v) {
    case EF_CONTRACT_LAYOUT_NCHW: return "nchw";
    case EF_CONTRACT_LAYOUT_NHWC: return "nhwc";
    case EF_CONTRACT_LAYOUT_FLAT: return "flat";
    default: return "unspecified";
  }
}
uint32_t layoutFromJson(const Json &v) {
  if (v.type() == Json::Type::Num) return static_cast<uint32_t>(v.asI64());
  const std::string s = v.asString();
  if (s == "nchw") return EF_CONTRACT_LAYOUT_NCHW;
  if (s == "nhwc") return EF_CONTRACT_LAYOUT_NHWC;
  if (s == "flat") return EF_CONTRACT_LAYOUT_FLAT;
  return EF_CONTRACT_LAYOUT_UNSPECIFIED;
}
const char *normalizationName(uint32_t v) {
  switch (v) {
    case EF_CONTRACT_NORMALIZATION_NONE: return "none";
    case EF_CONTRACT_NORMALIZATION_UNIT_RANGE_0_1: return "unit_0_1";
    case EF_CONTRACT_NORMALIZATION_UNIT_RANGE_MINUS1_1: return "unit_minus1_1";
    case EF_CONTRACT_NORMALIZATION_AFFINE_DECLARED: return "affine";
    default: return "unspecified";
  }
}
uint32_t normalizationFromJson(const Json &v) {
  if (v.type() == Json::Type::Num) return static_cast<uint32_t>(v.asI64());
  const std::string s = v.asString();
  if (s == "none") return EF_CONTRACT_NORMALIZATION_NONE;
  if (s == "unit_0_1") return EF_CONTRACT_NORMALIZATION_UNIT_RANGE_0_1;
  if (s == "unit_minus1_1") return EF_CONTRACT_NORMALIZATION_UNIT_RANGE_MINUS1_1;
  if (s == "affine") return EF_CONTRACT_NORMALIZATION_AFFINE_DECLARED;
  return EF_CONTRACT_NORMALIZATION_UNSPECIFIED;
}
const char *semanticName(uint32_t v) {
  switch (v) {
    case EF_CONTRACT_SEMANTIC_GENERIC: return "generic";
    case EF_CONTRACT_SEMANTIC_IMAGE_RGB: return "image_rgb";
    case EF_CONTRACT_SEMANTIC_IMAGE_GRAYSCALE: return "image_gray";
    case EF_CONTRACT_SEMANTIC_EMBEDDING: return "embedding";
    case EF_CONTRACT_SEMANTIC_LOGITS: return "logits";
    case EF_CONTRACT_SEMANTIC_COORDINATES: return "coordinates";
    case EF_CONTRACT_SEMANTIC_BOOLEAN_METADATA: return "bool_meta";
    case EF_CONTRACT_SEMANTIC_STATISTICS: return "statistics";
    default: return "unspecified";
  }
}
uint32_t semanticFromJson(const Json &v) {
  if (v.type() == Json::Type::Num) return static_cast<uint32_t>(v.asI64());
  const std::string s = v.asString();
  if (s == "generic") return EF_CONTRACT_SEMANTIC_GENERIC;
  if (s == "image_rgb") return EF_CONTRACT_SEMANTIC_IMAGE_RGB;
  if (s == "image_gray") return EF_CONTRACT_SEMANTIC_IMAGE_GRAYSCALE;
  if (s == "embedding") return EF_CONTRACT_SEMANTIC_EMBEDDING;
  if (s == "logits") return EF_CONTRACT_SEMANTIC_LOGITS;
  if (s == "coordinates") return EF_CONTRACT_SEMANTIC_COORDINATES;
  if (s == "bool_meta") return EF_CONTRACT_SEMANTIC_BOOLEAN_METADATA;
  if (s == "statistics") return EF_CONTRACT_SEMANTIC_STATISTICS;
  return EF_CONTRACT_SEMANTIC_UNSPECIFIED;
}
const char *optionalityName(uint32_t v) {
  switch (v) {
    case EF_CONTRACT_OPTIONALITY_REQUIRED: return "required";
    case EF_CONTRACT_OPTIONALITY_OPTIONAL: return "optional";
    default: return "unspecified";
  }
}
uint32_t optionalityFromJson(const Json &v) {
  if (v.type() == Json::Type::Num) return static_cast<uint32_t>(v.asI64());
  const std::string s = v.asString();
  if (s == "required") return EF_CONTRACT_OPTIONALITY_REQUIRED;
  if (s == "optional") return EF_CONTRACT_OPTIONALITY_OPTIONAL;
  return EF_CONTRACT_OPTIONALITY_UNSPECIFIED;
}

void parseContractJson(const Json &j, ef_contract_t *c) {
  std::memset(c, 0, sizeof *c);
  c->struct_size = sizeof *c;
  c->struct_version = EF_CONTRACT_VERSION;
  edgeflow::rnbridge::copyFixed(c->contract_id, sizeof c->contract_id, j.require("contractId").asString());
  c->contract_version = j.u64("contractVersion", 1);
  c->schema_version = j.u32("schemaVersion", EF_CONTRACT_SCHEMA_VERSION);
  c->flags = j.u32("flags", 0);
  edgeflow::rnbridge::copyFixed(c->metadata_namespace, sizeof c->metadata_namespace, j.str("metadataNamespace", ""));
  const std::string meta = j.str("appMetadataBase64", "");
  if (!meta.empty()) {
    const std::vector<uint8_t> bytes = edgeflow::rnbridge::fromBase64(meta, "contract.appMetadata");
    if (bytes.size() > EF_CONTRACT_MAX_METADATA_BYTES) throw edgeflow::rnbridge::JsonError("contract: metadata too large");
    std::memcpy(c->app_metadata, bytes.data(), bytes.size());
    c->app_metadata_size = static_cast<uint32_t>(bytes.size());
  }
  auto parseTensor = [](const Json &t, ef_contract_tensor_t *out) {
    std::memset(out, 0, sizeof *out);
    out->struct_size = sizeof *out;
    out->struct_version = EF_CONTRACT_TENSOR_VERSION;
    edgeflow::rnbridge::copyFixed(out->port_name, sizeof out->port_name, t.require("portName").asString());
    out->dtype = edgeflow::rnbridge::dtypeFromJson(t.require("dtype"));
    out->layout = layoutFromJson(t.require("layout"));
    out->optionality = optionalityFromJson(t.require("optionality"));
    out->normalization = normalizationFromJson(t.require("normalization"));
    out->semantic = semanticFromJson(t.require("semantic"));
    out->quantization_bits = t.u32("quantizationBits", 0);
    out->flags = t.u32("flags", 0);
    const auto &mins = t.arrayField("shapeMin");
    const auto &maxs = t.arrayField("shapeMax");
    if (mins.empty() || mins.size() > EF_MAX_TENSOR_RANK || mins.size() != maxs.size()) {
      throw edgeflow::rnbridge::JsonError("contract: shapeMin/shapeMax must have equal rank 1..8");
    }
    out->rank = static_cast<uint32_t>(mins.size());
    for (size_t i = 0; i < mins.size(); ++i) {
      out->shape_min[i] = mins[i].asI64();
      out->shape_max[i] = maxs[i].asI64();
    }
    out->has_bounds = (t.boolean("hasBounds", false)) ? 1u : 0u;
    out->value_min = t.number("valueMin", 0);
    out->value_max = t.number("valueMax", 0);
  };
  const auto &inputs = j.arrayField("inputs");
  const auto &outputs = j.arrayField("outputs");
  if (inputs.size() > EF_CONTRACT_MAX_PORTS || outputs.size() > EF_CONTRACT_MAX_PORTS) {
    throw edgeflow::rnbridge::JsonError("contract: too many ports");
  }
  c->input_count = static_cast<uint32_t>(inputs.size());
  for (size_t i = 0; i < inputs.size(); ++i) parseTensor(inputs[i], &c->inputs[i]);
  c->output_count = static_cast<uint32_t>(outputs.size());
  for (size_t i = 0; i < outputs.size(); ++i) parseTensor(outputs[i], &c->outputs[i]);
}

Json contractJson(const ef_contract_t &c) {
  Json out = Json::object();
  out.set("contractId", Json(c.contract_id));
  out.set("contractVersion", Json(static_cast<double>(c.contract_version)));
  out.set("schemaVersion", Json(static_cast<int64_t>(c.schema_version)));
  out.set("metadataNamespace", Json(c.metadata_namespace));
  out.set("appMetadataBase64", Json(edgeflow::rnbridge::toBase64(c.app_metadata, c.app_metadata_size)));
  auto tensorJson = [](const ef_contract_tensor_t &t) {
    Json o = Json::object();
    o.set("portName", Json(t.port_name));
    o.set("dtype", Json(edgeflow::rnbridge::dtypeName(t.dtype)));
    o.set("layout", Json(layoutName(t.layout)));
    o.set("optionality", Json(optionalityName(t.optionality)));
    o.set("normalization", Json(normalizationName(t.normalization)));
    o.set("semantic", Json(semanticName(t.semantic)));
    o.set("quantizationBits", Json(static_cast<int64_t>(t.quantization_bits)));
    o.set("flags", Json(static_cast<int64_t>(t.flags)));
    o.set("rank", Json(static_cast<int64_t>(t.rank)));
    Json mins = Json::array();
    Json maxs = Json::array();
    const uint32_t rank = std::min<uint32_t>(t.rank, EF_MAX_TENSOR_RANK);
    for (uint32_t i = 0; i < rank; ++i) {
      mins.push(Json(static_cast<double>(t.shape_min[i])));
      maxs.push(Json(static_cast<double>(t.shape_max[i])));
    }
    o.set("shapeMin", mins);
    o.set("shapeMax", maxs);
    o.set("hasBounds", Json(t.has_bounds != 0));
    o.set("valueMin", Json(t.value_min));
    o.set("valueMax", Json(t.value_max));
    return o;
  };
  Json ins = Json::array();
  for (uint32_t i = 0; i < std::min<uint32_t>(c.input_count, EF_CONTRACT_MAX_PORTS); ++i) ins.push(tensorJson(c.inputs[i]));
  Json outs = Json::array();
  for (uint32_t i = 0; i < std::min<uint32_t>(c.output_count, EF_CONTRACT_MAX_PORTS); ++i) outs.push(tensorJson(c.outputs[i]));
  out.set("inputs", ins);
  out.set("outputs", outs);
  return out;
}

Json contractErrorJson(const ef_contract_error_t &e) {
  Json out = Json::object();
  out.set("status", Json(static_cast<int64_t>(e.status)));
  out.set("layer", Json(static_cast<int64_t>(e.layer)));
  out.set("code", Json(static_cast<int64_t>(e.code)));
  out.set("portIndex", Json(static_cast<int64_t>(e.port_index)));
  out.set("portName", Json(e.port_name));
  out.set("field", Json(e.field));
  out.set("message", Json(e.message));
  return out;
}

void initContractError(ef_contract_error_t *e) {
  std::memset(e, 0, sizeof *e);
  e->struct_size = sizeof *e;
  e->struct_version = EF_CONTRACT_ERROR_VERSION;
  e->port_index = -1;
}

struct ParsedBoundValues {
  std::vector<ef_contract_bound_value_t> bindings;
  std::vector<std::unique_ptr<ParsedTensorInput>> tensors;
  explicit ParsedBoundValues(const Json &array) {
    const auto &items = array.items();
    bindings.resize(items.size());
    tensors.reserve(items.size());
    for (size_t i = 0; i < items.size(); ++i) {
      const Json &src = items[i];
      ef_contract_bound_value_t &b = bindings[i];
      std::memset(&b, 0, sizeof b);
      b.struct_size = sizeof b;
      b.struct_version = EF_CONTRACT_BOUND_VALUE_VERSION;
      edgeflow::rnbridge::copyFixed(b.port_name, sizeof b.port_name, src.require("portName").asString());
      b.present = src.boolean("present", true) ? 1u : 0u;
      b.layout = src.find("layout") != nullptr ? layoutFromJson(src.require("layout")) : EF_CONTRACT_LAYOUT_UNSPECIFIED;
      const Json *tensor = src.find("tensor");
      if (b.present != 0 && tensor != nullptr && tensor->isObj()) {
        tensors.push_back(std::unique_ptr<ParsedTensorInput>(new ParsedTensorInput(*tensor)));
        b.tensor = &tensors.back()->desc;
      }
    }
  }
};

void parseOpRefs(const std::vector<Json> &items, ef_predictor_op_ref_t *ops, uint32_t *count) {
  if (items.size() > EF_PREDICTOR_MAX_OPS) throw edgeflow::rnbridge::JsonError("predictor: too many ops");
  *count = static_cast<uint32_t>(items.size());
  for (size_t i = 0; i < items.size(); ++i) {
    std::memset(&ops[i], 0, sizeof ops[i]);
    edgeflow::rnbridge::copyFixed(ops[i].operation_id, sizeof ops[i].operation_id, items[i].require("operationId").asString());
    ops[i].operation_version = items[i].u64("operationVersion", 1);
  }
}

Json opRefsJson(const ef_predictor_op_ref_t *ops, uint32_t count) {
  Json out = Json::array();
  for (uint32_t i = 0; i < count && i < EF_PREDICTOR_MAX_OPS; ++i) {
    Json o = Json::object();
    o.set("operationId", Json(ops[i].operation_id));
    o.set("operationVersion", Json(static_cast<double>(ops[i].operation_version)));
    out.push(o);
  }
  return out;
}

void parsePredictorSpec(const Json &j, ef_predictor_spec_t *s) {
  std::memset(s, 0, sizeof *s);
  s->struct_size = sizeof *s;
  s->struct_version = EF_PREDICTOR_SPEC_VERSION;
  edgeflow::rnbridge::copyFixed(s->predictor_id, sizeof s->predictor_id, j.require("predictorId").asString());
  s->predictor_version = j.u64("predictorVersion", 1);
  edgeflow::rnbridge::copyFixed(s->model_id, sizeof s->model_id, j.require("modelId").asString());
  s->model_version = j.i64("modelVersion", 0);
  edgeflow::rnbridge::copyFixed(s->variant, sizeof s->variant, j.str("variant", ""));
  edgeflow::rnbridge::copyFixed(s->manifest_digest, sizeof s->manifest_digest, j.require("manifestDigest").asString());
  parseContractJson(j.require("inputContract"), &s->input_contract);
  parseContractJson(j.require("outputContract"), &s->output_contract);
  parseContractJson(j.require("modelInputContract"), &s->model_input_contract);
  parseContractJson(j.require("modelOutputContract"), &s->model_output_contract);
  edgeflow::rnbridge::copyFixed(s->provider_id, sizeof s->provider_id, j.str("providerId", ""));
  s->provider_version = j.u64("providerVersion", 0);
  parseOpRefs(j.arrayField("preprocessOps"), s->preprocess_ops, &s->preprocess_count);
  parseOpRefs(j.arrayField("postprocessOps"), s->postprocess_ops, &s->postprocess_count);
  edgeflow::rnbridge::copyFixed(s->required_runtime_id, sizeof s->required_runtime_id, j.str("requiredRuntimeId", ""));
  edgeflow::rnbridge::copyFixed(s->required_capability_snapshot_key, sizeof s->required_capability_snapshot_key, j.str("requiredCapabilitySnapshotKey", ""));
  s->flags = j.u32("flags", 0);
}

Json predictorSpecJson(const ef_predictor_spec_t &s) {
  Json out = Json::object();
  out.set("predictorId", Json(s.predictor_id));
  out.set("predictorVersion", Json(static_cast<double>(s.predictor_version)));
  out.set("modelId", Json(s.model_id));
  out.set("modelVersion", Json(s.model_version));
  out.set("variant", Json(s.variant));
  out.set("manifestDigest", Json(s.manifest_digest));
  out.set("inputContract", contractJson(s.input_contract));
  out.set("outputContract", contractJson(s.output_contract));
  out.set("modelInputContract", contractJson(s.model_input_contract));
  out.set("modelOutputContract", contractJson(s.model_output_contract));
  out.set("providerId", Json(s.provider_id));
  out.set("providerVersion", Json(static_cast<double>(s.provider_version)));
  out.set("preprocessOps", opRefsJson(s.preprocess_ops, s.preprocess_count));
  out.set("postprocessOps", opRefsJson(s.postprocess_ops, s.postprocess_count));
  out.set("requiredRuntimeId", Json(s.required_runtime_id));
  out.set("requiredCapabilitySnapshotKey", Json(s.required_capability_snapshot_key));
  return out;
}

Json predictorResolutionJson(const ef_predictor_resolution_t &r) {
  Json out = Json::object();
  out.set("predictorId", Json(r.predictor_id));
  out.set("predictorVersion", Json(static_cast<double>(r.predictor_version)));
  out.set("modelId", Json(r.model_id));
  out.set("modelVersion", Json(r.model_version));
  out.set("variant", Json(r.variant));
  out.set("manifestDigest", Json(r.manifest_digest));
  out.set("artifactSha256", Json(r.artifact_sha256));
  out.set("artifactBytes", Json(static_cast<double>(r.artifact_bytes)));
  out.set("modelState", Json(static_cast<int64_t>(r.model_state)));
  out.set("modelVerdict", Json(static_cast<int64_t>(r.model_verdict)));
  out.set("trusted", Json(r.trusted != 0));
  out.set("trustMetadataDigest", Json(r.trust_metadata_digest));
  out.set("trustKeyId", Json(r.trust_key_id));
  out.set("providerId", Json(r.provider_id));
  out.set("providerVersion", Json(static_cast<double>(r.provider_version)));
  out.set("inputContractDigest", Json(r.input_contract_digest));
  out.set("outputContractDigest", Json(r.output_contract_digest));
  out.set("modelInputContractDigest", Json(r.model_input_contract_digest));
  out.set("modelOutputContractDigest", Json(r.model_output_contract_digest));
  out.set("preprocessOps", opRefsJson(r.preprocess_ops, r.preprocess_count));
  out.set("postprocessOps", opRefsJson(r.postprocess_ops, r.postprocess_count));
  out.set("resolutionDigest", Json(r.resolution_digest));
  Json rt = Json::object();
  const ef_runtime_resolution_t &rr = r.runtime_resolution;
  rt.set("modelId", Json(rr.model_id));
  rt.set("version", Json(rr.version));
  rt.set("variant", Json(rr.variant));
  rt.set("manifestDigest", Json(rr.manifest_digest));
  rt.set("artifactSha256", Json(rr.artifact_sha256));
  rt.set("artifactBytes", Json(static_cast<double>(rr.artifact_bytes)));
  rt.set("runtimeId", Json(rr.runtime_id));
  rt.set("runtimeVersion", Json(rr.runtime_version));
  rt.set("buildId", Json(rr.build_id));
  rt.set("snapshotKey", Json(rr.snapshot_key));
  rt.set("state", Json(static_cast<int64_t>(rr.state)));
  rt.set("verdict", Json(static_cast<int64_t>(rr.verdict)));
  rt.set("reasons", Json(static_cast<int64_t>(rr.reasons)));
  rt.set("detail", Json(rr.detail));
  out.set("runtimeResolution", rt);
  return out;
}

std::unique_ptr<ParsedRuntimeCapabilities> OptionalRuntimeCaps(NSString *capsJson) {
  if (capsJson == nil || [capsJson isKindOfClass:[NSNull class]] || capsJson.length == 0) return nullptr;
  return std::unique_ptr<ParsedRuntimeCapabilities>(new ParsedRuntimeCapabilities(Json::parse(ToStd(capsJson))));
}

struct ParsedPredictorResolution {
  ef_predictor_resolution_t resolution{};
  std::unique_ptr<ParsedResolution> runtime;
  explicit ParsedPredictorResolution(const Json &j) {
    runtime.reset(new ParsedResolution(j.require("runtimeResolution")));
    std::memset(&resolution, 0, sizeof resolution);
    resolution.struct_size = sizeof resolution;
    resolution.struct_version = EF_PREDICTOR_RESOLUTION_VERSION;
    edgeflow::rnbridge::copyFixed(resolution.predictor_id, sizeof resolution.predictor_id, j.require("predictorId").asString());
    resolution.predictor_version = j.u64("predictorVersion", 1);
    edgeflow::rnbridge::copyFixed(resolution.model_id, sizeof resolution.model_id, j.require("modelId").asString());
    resolution.model_version = j.i64("modelVersion", 0);
    edgeflow::rnbridge::copyFixed(resolution.variant, sizeof resolution.variant, j.str("variant", ""));
    edgeflow::rnbridge::copyFixed(resolution.manifest_digest, sizeof resolution.manifest_digest, j.require("manifestDigest").asString());
    edgeflow::rnbridge::copyFixed(resolution.artifact_sha256, sizeof resolution.artifact_sha256, j.require("artifactSha256").asString());
    resolution.artifact_bytes = j.u64("artifactBytes", 0);
    resolution.model_state = static_cast<ef_model_state_t>(j.i64("modelState", 0));
    resolution.model_verdict = static_cast<ef_model_verdict_t>(j.i64("modelVerdict", 0));
    resolution.trusted = j.boolean("trusted", false) ? 1u : 0u;
    edgeflow::rnbridge::copyFixed(resolution.trust_metadata_digest, sizeof resolution.trust_metadata_digest, j.str("trustMetadataDigest", ""));
    edgeflow::rnbridge::copyFixed(resolution.trust_key_id, sizeof resolution.trust_key_id, j.str("trustKeyId", ""));
    edgeflow::rnbridge::copyFixed(resolution.provider_id, sizeof resolution.provider_id, j.str("providerId", ""));
    resolution.provider_version = j.u64("providerVersion", 0);
    edgeflow::rnbridge::copyFixed(resolution.input_contract_digest, sizeof resolution.input_contract_digest, j.str("inputContractDigest", ""));
    edgeflow::rnbridge::copyFixed(resolution.output_contract_digest, sizeof resolution.output_contract_digest, j.str("outputContractDigest", ""));
    edgeflow::rnbridge::copyFixed(resolution.model_input_contract_digest, sizeof resolution.model_input_contract_digest, j.str("modelInputContractDigest", ""));
    edgeflow::rnbridge::copyFixed(resolution.model_output_contract_digest, sizeof resolution.model_output_contract_digest, j.str("modelOutputContractDigest", ""));
    parseOpRefs(j.arrayField("preprocessOps"), resolution.preprocess_ops, &resolution.preprocess_count);
    parseOpRefs(j.arrayField("postprocessOps"), resolution.postprocess_ops, &resolution.postprocess_count);
    edgeflow::rnbridge::copyFixed(resolution.resolution_digest, sizeof resolution.resolution_digest, j.require("resolutionDigest").asString());
    resolution.runtime_resolution = *runtime->get();
    resolution.flags = j.u32("flags", 0);
  }
};

// --- M9 helpers: failure taxonomy, retry, breaker, fallback, adaptive --------

void initRelError(ef_reliability_error_t *e) {
  std::memset(e, 0, sizeof *e);
  e->struct_size = sizeof *e;
  e->struct_version = EF_RELIABILITY_ERROR_VERSION;
}
Json relErrorJson(const ef_reliability_error_t &e) {
  Json out = Json::object();
  out.set("status", Json(static_cast<int64_t>(e.status)));
  out.set("code", Json(static_cast<int64_t>(e.code)));
  out.set("field", Json(e.field));
  out.set("message", Json(e.message));
  return out;
}
void parseFailureInfo(const Json &j, ef_failure_info_t *f) {
  std::memset(f, 0, sizeof *f);
  f->struct_size = sizeof *f;
  f->struct_version = EF_FAILURE_INFO_VERSION;
  f->status = static_cast<ef_status_t>(j.i64("status", 0));
  f->failure_class = j.u32("failureClass", 0);
  f->retryable = j.boolean("retryable", false) ? 1u : 0u;
  f->idempotency = j.u32("idempotency", 0);
  f->operation = j.u32("operation", 0);
  f->cleanup_owner = j.u32("cleanupOwner", 0);
  f->recovery_hint = j.u32("recoveryHint", 0);
  f->user_action = j.u32("userAction", 0);
  f->side_effects_possible = j.boolean("sideEffectsPossible", false) ? 1u : 0u;
  f->stable_code = j.u32("stableCode", 0);
  f->safe_native_code = j.u32("safeNativeCode", 0);
  edgeflow::rnbridge::copyFixed(f->safe_native_category, sizeof f->safe_native_category, j.str("safeNativeCategory", ""));
  f->telemetry_reason = j.u32("telemetryReason", 0);
  f->flags = j.u32("flags", 0);
}
Json failureInfoJson(const ef_failure_info_t &f) {
  Json out = Json::object();
  out.set("status", Json(static_cast<int64_t>(f.status)));
  out.set("failureClass", Json(static_cast<int64_t>(f.failure_class)));
  out.set("retryable", Json(f.retryable != 0));
  out.set("idempotency", Json(static_cast<int64_t>(f.idempotency)));
  out.set("operation", Json(static_cast<int64_t>(f.operation)));
  out.set("cleanupOwner", Json(static_cast<int64_t>(f.cleanup_owner)));
  out.set("recoveryHint", Json(static_cast<int64_t>(f.recovery_hint)));
  out.set("userAction", Json(static_cast<int64_t>(f.user_action)));
  out.set("sideEffectsPossible", Json(f.side_effects_possible != 0));
  out.set("stableCode", Json(static_cast<int64_t>(f.stable_code)));
  out.set("safeNativeCode", Json(static_cast<int64_t>(f.safe_native_code)));
  out.set("safeNativeCategory", Json(f.safe_native_category));
  out.set("telemetryReason", Json(static_cast<int64_t>(f.telemetry_reason)));
  out.set("flags", Json(static_cast<int64_t>(f.flags)));
  return out;
}
void parseRetryPolicy(const Json &j, ef_retry_policy_t *p) {
  std::memset(p, 0, sizeof *p);
  p->struct_size = sizeof *p;
  p->struct_version = EF_RETRY_POLICY_VERSION;
  p->policy_version = j.u32("policyVersion", 1);
  p->max_attempts = j.u32("maxAttempts", 1);
  p->total_time_budget_ns = j.u64("totalTimeBudgetNs", 0);
  p->initial_backoff_ns = j.u64("initialBackoffNs", 0);
  p->max_backoff_ns = j.u64("maxBackoffNs", 0);
  p->jitter_policy = j.u32("jitterPolicy", 1);
  p->allow_compensatable_retry = j.boolean("allowCompensatableRetry", false) ? 1u : 0u;
  p->flags = j.u32("flags", 0);
}
void parseFallbackPolicy(const Json &j, ef_fallback_policy_t *p) {
  std::memset(p, 0, sizeof *p);
  p->struct_size = sizeof *p;
  p->struct_version = EF_FALLBACK_POLICY_VERSION;
  p->policy_version = j.u32("policyVersion", 1);
  p->allow_fallback = j.boolean("allowFallback", false) ? 1u : 0u;
  p->allow_semantic_change = j.boolean("allowSemanticChange", false) ? 1u : 0u;
  p->allow_quality_reduction = j.boolean("allowQualityReduction", false) ? 1u : 0u;
  p->allowed_step_mask = j.u32("allowedStepMask", 0);
  p->min_quality_rank = j.u32("minQualityRank", 0);
  p->recovery_dwell_ns = j.u64("recoveryDwellNs", 0);
  p->flags = j.u32("flags", 0);
}
void parseAdaptivePolicy(const Json &j, ef_adaptive_policy_t *p) {
  std::memset(p, 0, sizeof *p);
  p->struct_size = sizeof *p;
  p->struct_version = EF_ADAPTIVE_POLICY_VERSION;
  p->policy_version = j.u32("policyVersion", 1);
  p->max_background_concurrency = j.u32("maxBackgroundConcurrency", 2);
  p->reduced_background_concurrency = j.u32("reducedBackgroundConcurrency", 1);
  p->allow_defer_best_effort = j.boolean("allowDeferBestEffort", false) ? 1u : 0u;
  p->min_signal_confidence = j.u32("minSignalConfidence", 0);
  p->signal_max_age_ns = j.u64("signalMaxAgeNs", 1);
  p->serious_dwell_ns = j.u64("seriousDwellNs", 1);
  p->critical_dwell_ns = j.u64("criticalDwellNs", 1);
  p->recovery_dwell_ns = j.u64("recoveryDwellNs", 1);
}
void parseAdaptiveSignal(const Json &j, ef_adaptive_signal_t *s) {
  s->value = j.u32("value", 0);
  s->source = j.u32("source", 0);
  s->confidence = j.u32("confidence", 0);
  s->freshness = j.u32("freshness", 0);
  s->age_ns = j.u64("ageNs", 0);
}
Json adaptiveStateJson(const ef_adaptive_state_t &s) {
  Json o = Json::object();
  o.set("policyVersion", Json(static_cast<int64_t>(s.policy_version)));
  o.set("level", Json(static_cast<int64_t>(s.level)));
  o.set("levelSinceNs", Json(static_cast<double>(s.level_since_ns)));
  o.set("pendingLevel", Json(static_cast<int64_t>(s.pending_level)));
  o.set("pendingSinceValid", Json(s.pending_since_valid != 0));
  o.set("pendingSinceNs", Json(static_cast<double>(s.pending_since_ns)));
  o.set("lastSnapshotNs", Json(static_cast<double>(s.last_snapshot_ns)));
  o.set("sequence", Json(static_cast<int64_t>(s.sequence)));
  return o;
}

// --- M10 helpers: generic bounded stream, packets, processor ------------------

void initStreamError(ef_stream_error_t *e) {
  std::memset(e, 0, sizeof *e);
  e->struct_size = sizeof *e;
  e->struct_version = EF_STREAM_ERROR_VERSION;
}
Json streamErrorJson(const ef_stream_error_t &e) {
  Json out = Json::object();
  out.set("status", Json(static_cast<int64_t>(e.status)));
  out.set("code", Json(static_cast<int64_t>(e.code)));
  out.set("field", Json(e.field));
  out.set("message", Json(e.message));
  return out;
}
Json streamPacketJson(const ef_stream_packet_t &p) {
  Json out = Json::object();
  out.set("streamId", Json(p.stream_id));
  out.set("sourceId", Json(p.source_id));
  out.set("edgeId", Json(p.edge_id));
  out.set("clockId", Json(p.clock_id));
  out.set("generation", Json(static_cast<double>(p.generation)));
  out.set("sequence", Json(static_cast<double>(p.sequence)));
  out.set("sourceTimestampNs", Json(static_cast<double>(p.source_timestamp_ns)));
  out.set("timestampMappingValid", Json(p.timestamp_mapping_valid != 0));
  out.set("clockMappingMethod", Json(static_cast<int64_t>(p.clock_mapping_method)));
  out.set("clockMappingOffsetNs", Json(static_cast<double>(p.clock_mapping_offset_ns)));
  out.set("clockMappingUncertaintyNs", Json(static_cast<double>(p.clock_mapping_uncertainty_ns)));
  out.set("clockMappingAgeNs", Json(static_cast<double>(p.clock_mapping_age_ns)));
  out.set("mappedMonotonicNs", Json(static_cast<double>(p.mapped_monotonic_ns)));
  out.set("payloadKind", Json(static_cast<int64_t>(p.payload_kind)));
  out.set("payloadDtype", Json(static_cast<int64_t>(p.payload_dtype)));
  out.set("payloadRank", Json(static_cast<int64_t>(p.payload_rank)));
  out.set("payloadLayout", Json(static_cast<int64_t>(p.payload_layout)));
  Json dims = Json::array();
  for (uint32_t i = 0; i < p.payload_rank && i < EF_STREAM_MAX_DIMENSIONS; ++i) dims.push(Json(static_cast<double>(p.payload_dims[i])));
  out.set("payloadDims", dims);
  out.set("payloadBytes", Json(static_cast<double>(p.payload_bytes)));
  out.set("payloadToken", Json(static_cast<double>(p.payload_token)));
  out.set("contractDigest", Json(p.contract_digest));
  out.set("flags", Json(static_cast<int64_t>(p.flags)));
  out.set("gapStartSequence", Json(static_cast<double>(p.gap_start_sequence)));
  out.set("gapCount", Json(static_cast<int64_t>(p.gap_count)));
  out.set("deadlineValid", Json(p.deadline_valid != 0));
  out.set("deadlineMonotonicNs", Json(static_cast<double>(p.deadline_monotonic_ns)));
  out.set("enqueueMonotonicNs", Json(static_cast<double>(p.enqueue_monotonic_ns)));
  return out;
}
void parseStreamPacket(const Json &j, ef_stream_packet_t *p) {
  std::memset(p, 0, sizeof *p);
  p->struct_size = sizeof *p;
  p->struct_version = EF_STREAM_PACKET_VERSION;
  edgeflow::rnbridge::copyFixed(p->stream_id, sizeof p->stream_id, j.str("streamId", ""));
  edgeflow::rnbridge::copyFixed(p->source_id, sizeof p->source_id, j.str("sourceId", ""));
  edgeflow::rnbridge::copyFixed(p->edge_id, sizeof p->edge_id, j.str("edgeId", ""));
  edgeflow::rnbridge::copyFixed(p->clock_id, sizeof p->clock_id, j.str("clockId", ""));
  p->generation = j.u64("generation", 0);
  p->sequence = j.u64("sequence", 0);
  p->source_timestamp_ns = j.u64("sourceTimestampNs", 0);
  p->timestamp_mapping_valid = j.boolean("timestampMappingValid", false) ? 1u : 0u;
  p->clock_mapping_method = j.u32("clockMappingMethod", 0);
  p->clock_mapping_offset_ns = j.u64("clockMappingOffsetNs", 0);
  p->clock_mapping_uncertainty_ns = j.u64("clockMappingUncertaintyNs", 0);
  p->clock_mapping_age_ns = j.u64("clockMappingAgeNs", 0);
  p->mapped_monotonic_ns = j.u64("mappedMonotonicNs", 0);
  p->payload_kind = j.u32("payloadKind", 1);
  p->payload_dtype = j.u32("payloadDtype", 0);
  p->payload_rank = j.u32("payloadRank", 0);
  p->payload_layout = j.u32("payloadLayout", 0);
  const auto &dims = j.arrayField("payloadDims");
  for (size_t i = 0; i < dims.size() && i < EF_STREAM_MAX_DIMENSIONS; ++i) p->payload_dims[i] = static_cast<uint64_t>(dims[i].asI64());
  p->payload_bytes = j.u64("payloadBytes", 0);
  p->payload_token = j.u64("payloadToken", 0);
  edgeflow::rnbridge::copyFixed(p->contract_digest, sizeof p->contract_digest, j.str("contractDigest", ""));
  p->flags = j.u32("flags", 0);
  p->gap_start_sequence = j.u64("gapStartSequence", 0);
  p->gap_count = j.u32("gapCount", 0);
  p->deadline_valid = j.boolean("deadlineValid", false) ? 1u : 0u;
  p->deadline_monotonic_ns = j.u64("deadlineMonotonicNs", 0);
  p->enqueue_monotonic_ns = j.u64("enqueueMonotonicNs", 0);
}
Json sourceResultJson(const ef_stream_source_result_t &r) {
  Json o = Json::object();
  o.set("state", Json(static_cast<int64_t>(r.state)));
  o.set("event", Json(static_cast<int64_t>(r.event)));
  o.set("generation", Json(static_cast<double>(r.generation)));
  o.set("droppedPackets", Json(static_cast<int64_t>(r.dropped_packets)));
  return o;
}
Json streamStatsJson(const ef_stream_stats_t &s) {
  Json o = Json::object();
  o.set("edgeId", Json(s.edge_id));
  o.set("capacityItems", Json(static_cast<int64_t>(s.capacity_items)));
  o.set("capacityBytes", Json(static_cast<double>(s.capacity_bytes)));
  o.set("policy", Json(static_cast<int64_t>(s.policy)));
  o.set("topology", Json(static_cast<int64_t>(s.topology)));
  o.set("items", Json(static_cast<int64_t>(s.items)));
  o.set("bytes", Json(static_cast<double>(s.bytes)));
  o.set("highWaterItems", Json(static_cast<int64_t>(s.high_water_items)));
  o.set("highWaterBytes", Json(static_cast<double>(s.high_water_bytes)));
  o.set("acceptedPackets", Json(static_cast<double>(s.accepted_packets)));
  o.set("droppedPackets", Json(static_cast<double>(s.dropped_packets)));
  o.set("droppedBytes", Json(static_cast<double>(s.dropped_bytes)));
  o.set("rejectedPackets", Json(static_cast<double>(s.rejected_packets)));
  o.set("staleGenerationRejected", Json(static_cast<double>(s.stale_generation_rejected)));
  o.set("sequenceRejected", Json(static_cast<double>(s.sequence_rejected)));
  o.set("deadlineRejected", Json(static_cast<double>(s.deadline_rejected)));
  o.set("gapPackets", Json(static_cast<double>(s.gap_packets)));
  o.set("gapSequences", Json(static_cast<double>(s.gap_sequences)));
  o.set("poppedPackets", Json(static_cast<double>(s.popped_packets)));
  o.set("activePayloadTokens", Json(static_cast<double>(s.active_payload_tokens)));
  o.set("releasedPayloads", Json(static_cast<double>(s.released_payloads)));
  o.set("doubleReleaseAttempts", Json(static_cast<double>(s.double_release_attempts)));
  o.set("eosSeen", Json(s.eos_seen != 0));
  return o;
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

// ---------------------------------------------------------------------------
// M6 — model-call DAG (compile + plan + synchronous coordinator run)
// ---------------------------------------------------------------------------

RCT_EXPORT_METHOD(pipelineCompile:(NSString *)descriptorJson
                  inputsJson:(NSString *)inputsJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    std::unique_ptr<ParsedPipelineCompile> parsed(
        new ParsedPipelineCompile(Json::parse(ToStd(descriptorJson)), Json::parse(ToStd(inputsJson))));
    ef_pipeline_plan_t *plan = nullptr;
    ef_pipeline_diagnostic_t diagnostic;
    std::memset(&diagnostic, 0, sizeof diagnostic);
    diagnostic.struct_size = sizeof diagnostic;
    diagnostic.struct_version = EF_PIPELINE_DIAGNOSTIC_VERSION;
    const ef_status_t status = ef_pipeline_compile(&parsed->descriptor, &parsed->inputs, &plan, &diagnostic);
    char digest[EF_MODEL_DIGEST_HEX + 1] = {0};
    if (status == EF_OK && plan != nullptr) {
      ef_pipeline_plan_digest(plan, digest);
    }
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("ok", Json(status == EF_OK && plan != nullptr));
    out.set("plan", Json(plan != nullptr ? HandleTo(plan) : 0.0));
    out.set("digest", Json(digest));
    out.set("diagnostic", pipelineDiagnosticJson(diagnostic));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(pipelinePlanDigest:(double)plan
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  char digest[EF_MODEL_DIGEST_HEX + 1] = {0};
  const ef_status_t status = ef_pipeline_plan_digest(HandleFrom<ef_pipeline_plan_t>(plan), digest);
  if (status != EF_OK) { RejectStatus(reject, status); return; }
  resolve([NSString stringWithUTF8String:digest]);
}

RCT_EXPORT_METHOD(pipelinePlanDestroy:(double)plan
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  ef_pipeline_plan_destroy(HandleFrom<ef_pipeline_plan_t>(plan));
  resolve(nil);
}

RCT_EXPORT_METHOD(pipelineRun:(double)plan
                  optionsJson:(NSString *)optionsJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const Json options = Json::parse(ToStd(optionsJson));
    const auto &inputJson = options.arrayField("inputs");
    std::vector<std::unique_ptr<ParsedTensorInput>> tensors;
    std::vector<ef_pipeline_input_binding_t> bindings(inputJson.size());
    tensors.reserve(inputJson.size());
    for (size_t i = 0; i < inputJson.size(); ++i) {
      tensors.push_back(std::unique_ptr<ParsedTensorInput>(new ParsedTensorInput(inputJson[i])));
      ef_pipeline_input_binding_t &b = bindings[i];
      std::memset(&b, 0, sizeof b);
      b.struct_size = sizeof b;
      b.struct_version = EF_PIPELINE_INPUT_BINDING_VERSION;
      b.node_id = inputJson[i].u32("nodeId", 0);
      edgeflow::rnbridge::copyFixed(b.port_id, sizeof b.port_id, inputJson[i].str("portId", ""));
      b.input = &tensors.back()->desc;
      b.flags = 0;
    }
    const auto &sessionJson = options.arrayField("sessions");
    std::vector<ef_pipeline_session_binding_t> sessions(sessionJson.size());
    for (size_t i = 0; i < sessionJson.size(); ++i) {
      const Json &src = sessionJson[i];
      ef_pipeline_session_binding_t &b = sessions[i];
      std::memset(&b, 0, sizeof b);
      b.struct_size = sizeof b;
      b.struct_version = EF_PIPELINE_SESSION_BINDING_VERSION;
      edgeflow::rnbridge::copyFixed(b.model_id, sizeof b.model_id, src.require("modelId").asString());
      b.model_version = src.u64("modelVersion", 0);
      edgeflow::rnbridge::copyFixed(b.variant, sizeof b.variant, src.str("variant", ""));
      edgeflow::rnbridge::copyFixed(b.manifest_digest, sizeof b.manifest_digest, src.require("manifestDigest").asString());
      b.session = HandleFrom<ef_session_t>(src.require("session").asNumber());
      b.flags = 0;
    }
    ef_pipeline_run_options_t runOptions;
    std::memset(&runOptions, 0, sizeof runOptions);
    runOptions.struct_size = sizeof runOptions;
    runOptions.struct_version = EF_PIPELINE_RUN_OPTIONS_VERSION;
    runOptions.scheduler = HandleFrom<ef_scheduler_t>(options.require("scheduler").asNumber());
    runOptions.inputs = bindings.empty() ? nullptr : bindings.data();
    runOptions.input_count = static_cast<uint32_t>(bindings.size());
    runOptions.sessions = sessions.empty() ? nullptr : sessions.data();
    runOptions.session_count = static_cast<uint32_t>(sessions.size());
    runOptions.deadline_offset_ns = options.u64("deadlineOffsetNs", 0);
    runOptions.max_inflight_nodes = options.u32("maxInflightNodes", 0);
    runOptions.max_live_intermediate_bytes = options.u64("maxLiveIntermediateBytes", 0);
    runOptions.max_live_values = options.u32("maxLiveValues", 0);
    runOptions.flags = options.u32("flags", 0);

    const uint32_t nodeStatusCapacity = options.u32("nodeStatusCapacity", EF_PIPELINE_MAX_NODES);
    const uint32_t outputCapacity = options.u32("outputCapacity", EF_PIPELINE_MAX_OUTPUTS);
    std::vector<ef_pipeline_node_status_t> nodeStatuses(nodeStatusCapacity);
    for (auto &entry : nodeStatuses) {
      std::memset(&entry, 0, sizeof entry);
      entry.struct_size = sizeof entry;
      entry.struct_version = EF_PIPELINE_NODE_STATUS_VERSION;
    }
    std::vector<ef_buf_t *> outputBufs(outputCapacity, nullptr);
    ef_pipeline_result_t result;
    std::memset(&result, 0, sizeof result);
    result.struct_size = sizeof result;
    result.struct_version = EF_PIPELINE_RESULT_VERSION;
    result.node_statuses = nodeStatuses.empty() ? nullptr : nodeStatuses.data();
    result.node_status_capacity = static_cast<uint32_t>(nodeStatuses.size());
    result.output_bufs = outputBufs.empty() ? nullptr : outputBufs.data();
    result.output_capacity = static_cast<uint32_t>(outputBufs.size());

    const ef_status_t status = ef_pipeline_run(HandleFrom<ef_pipeline_plan_t>(plan), &runOptions, &result);
    const bool terminal = status == EF_OK || status == EF_RUNTIME_ERROR || status == EF_CANCELLED || status == EF_TIMEOUT;
    if (!terminal && result.run_status == 0) {
      for (ef_buf_t *buf : outputBufs) { if (buf != nullptr) ef_buf_release(buf); }
      RejectStatus(reject, status);
      return;
    }
    std::vector<OutputPayload> outputs;
    for (uint32_t i = 0; i < result.output_count && i < outputBufs.size(); ++i) {
      ef_buf_t *buf = outputBufs[i];
      if (buf == nullptr) continue;
      const void *view = nullptr;
      size_t size = 0;
      if (ef_buf_data(buf, &view, &size) == EF_OK) {
        OutputPayload payload;
        payload.dataBase64 = edgeflow::rnbridge::toBase64(static_cast<const uint8_t *>(view), size);
        payload.byteLength = size;
        outputs.push_back(std::move(payload));
      }
      ef_buf_release(buf);
    }
    Json out = pipelineResultJson(result, outputs);
    out.set("status", Json(static_cast<int64_t>(status)));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}
// ---------------------------------------------------------------------------
// M7 — observability (closed typed events, bounded ring, report, inspector, export)
// ---------------------------------------------------------------------------

RCT_EXPORT_METHOD(telemetryConfigure:(NSString *)configJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const Json config = Json::parse(ToStd(configJson));
    ef_telemetry_config_t cfg;
    std::memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg;
    cfg.struct_version = EF_TELEMETRY_CONFIG_VERSION;
    cfg.enabled = config.boolean("enabled", false) ? 1u : 0u;
    cfg.export_enabled = config.boolean("exportEnabled", false) ? 1u : 0u;
    cfg.capacity = config.u32("capacity", 256);
    cfg.export_batch_max = config.u32("exportBatchMax", 16);
    cfg.export_min_interval_ns = config.u64("exportMinIntervalNs", 0);
    cfg.sampling_divisor = config.u32("samplingDivisor", 1);
    cfg.flags = config.u32("flags", 0);
    ef_telemetry_t *telemetry = nullptr;
    const ef_status_t status = ef_telemetry_configure(&cfg, &telemetry);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve(@(HandleTo(telemetry)));
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(telemetryDestroy:(double)telemetry
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  ef_telemetry_destroy(HandleFrom<ef_telemetry_t>(telemetry));
  resolve(nil);
}

RCT_EXPORT_METHOD(telemetryValidateEvent:(NSString *)eventJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const Json json = Json::parse(ToStd(eventJson));
    ef_telemetry_event_t event;
    parseTelemetryEvent(json, &event);
    ef_telemetry_validation_t validation;
    std::memset(&validation, 0, sizeof validation);
    validation.struct_size = sizeof validation;
    validation.struct_version = EF_TELEMETRY_VALIDATION_VERSION;
    const ef_status_t status = ef_telemetry_validate_event(&event, &validation);
    Json out = Json::object();
    out.set("valid", Json(status == EF_OK && validation.code == EF_TELEMETRY_VALIDATION_OK));
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("code", Json(static_cast<int64_t>(validation.code)));
    out.set("fieldId", Json(static_cast<int64_t>(validation.field_id)));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(telemetryEmit:(double)telemetry
                  eventJson:(NSString *)eventJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const Json json = Json::parse(ToStd(eventJson));
    ef_telemetry_event_t event;
    parseTelemetryEvent(json, &event);
    const ef_status_t status = ef_telemetry_emit(HandleFrom<ef_telemetry_t>(telemetry), &event);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve(nil);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(telemetrySnapshot:(double)telemetry
                  queryJson:(NSString *)queryJson
                  capacity:(double)capacity
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const Json queryJsonParsed = Json::parse(ToStd(queryJson));
    ef_telemetry_query_t query;
    std::memset(&query, 0, sizeof query);
    query.struct_size = sizeof query;
    query.struct_version = EF_TELEMETRY_QUERY_VERSION;
    query.run_id = queryJsonParsed.u64("runId", 0);
    query.trace_id = queryJsonParsed.u64("traceId", 0);
    query.event_code = static_cast<ef_telemetry_event_code_t>(queryJsonParsed.i64("eventCode", 0));
    query.flags = queryJsonParsed.u32("flags", 0);
    const uint32_t cap = capacity > 0 ? (uint32_t)capacity : 64;
    std::vector<ef_telemetry_event_t> records(cap);
    for (auto &entry : records) {
      std::memset(&entry, 0, sizeof entry);
      entry.struct_size = sizeof entry;
      entry.struct_version = EF_TELEMETRY_EVENT_VERSION;
    }
    ef_telemetry_snapshot_info_t info;
    std::memset(&info, 0, sizeof info);
    info.struct_size = sizeof info;
    info.struct_version = EF_TELEMETRY_SNAPSHOT_INFO_VERSION;
    const ef_status_t status = ef_telemetry_snapshot(
        HandleFrom<ef_telemetry_t>(telemetry), &query, records.empty() ? nullptr : records.data(), cap, &info);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    Json out = Json::object();
    Json infoJson = Json::object();
    infoJson.set("capacity", Json(static_cast<int64_t>(info.capacity)));
    infoJson.set("stored", Json(static_cast<int64_t>(info.stored)));
    infoJson.set("returned", Json(static_cast<int64_t>(info.returned)));
    infoJson.set("totalMatched", Json(static_cast<int64_t>(info.total_matched)));
    infoJson.set("eventsSeen", Json(static_cast<int64_t>(info.events_seen)));
    infoJson.set("eventsAccepted", Json(static_cast<int64_t>(info.events_accepted)));
    infoJson.set("droppedInvalid", Json(static_cast<int64_t>(info.dropped_invalid)));
    infoJson.set("droppedOverflow", Json(static_cast<int64_t>(info.dropped_overflow)));
    infoJson.set("droppedSampled", Json(static_cast<int64_t>(info.dropped_sampled)));
    infoJson.set("partialEvidence", Json(info.partial_evidence != 0));
    infoJson.set("incomplete", Json(info.incomplete != 0));
    out.set("info", infoJson);
    Json list = Json::array();
    const uint32_t count = std::min(info.returned, cap);
    for (uint32_t i = 0; i < count; ++i) list.push(telemetryEventJson(records[i]));
    out.set("records", list);
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(telemetryReport:(double)telemetry
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_telemetry_report_t report;
    std::memset(&report, 0, sizeof report);
    report.struct_size = sizeof report;
    report.struct_version = EF_TELEMETRY_REPORT_VERSION;
    const ef_status_t status = ef_telemetry_report(HandleFrom<ef_telemetry_t>(telemetry), &report);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve([NSString stringWithUTF8String:telemetryReportJson(report).dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(telemetryInspect:(double)telemetry
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_telemetry_inspector_t inspector;
    std::memset(&inspector, 0, sizeof inspector);
    inspector.struct_size = sizeof inspector;
    inspector.struct_version = EF_TELEMETRY_INSPECTOR_VERSION;
    const ef_status_t status = ef_telemetry_inspect(HandleFrom<ef_telemetry_t>(telemetry), &inspector);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    resolve([NSString stringWithUTF8String:telemetryInspectorJson(inspector).dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(telemetryInspectRun:(double)telemetry
                  runId:(double)runId
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_telemetry_run_inspection_t inspect;
    std::memset(&inspect, 0, sizeof inspect);
    inspect.struct_size = sizeof inspect;
    inspect.struct_version = EF_TELEMETRY_RUN_INSPECTION_VERSION;
    const ef_status_t status = ef_telemetry_inspect_run(HandleFrom<ef_telemetry_t>(telemetry), (uint64_t)runId, &inspect);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    Json out = Json::object();
    out.set("runId", Json(static_cast<double>(inspect.run_id)));
    out.set("traceId", Json(static_cast<double>(inspect.trace_id)));
    out.set("runStarted", Json(inspect.run_started != 0));
    out.set("runFinished", Json(inspect.run_finished != 0));
    out.set("incomplete", Json(inspect.incomplete != 0));
    out.set("partialEvidence", Json(inspect.partial_evidence != 0));
    out.set("recordCount", Json(static_cast<int64_t>(inspect.record_count)));
    out.set("nodeStartedCount", Json(static_cast<int64_t>(inspect.node_started_count)));
    out.set("nodeFinishedCount", Json(static_cast<int64_t>(inspect.node_finished_count)));
    out.set("nodesSucceeded", Json(static_cast<int64_t>(inspect.nodes_succeeded)));
    out.set("nodesFailed", Json(static_cast<int64_t>(inspect.nodes_failed)));
    out.set("nodesCancelled", Json(static_cast<int64_t>(inspect.nodes_cancelled)));
    out.set("nodesSkipped", Json(static_cast<int64_t>(inspect.nodes_skipped)));
    out.set("taskEvents", Json(static_cast<int64_t>(inspect.task_events)));
    out.set("sessionEvents", Json(static_cast<int64_t>(inspect.session_events)));
    out.set("terminalRunStatus", Json(static_cast<int64_t>(inspect.terminal_run_status)));
    out.set("terminalStatus", Json(static_cast<int64_t>(inspect.terminal_status)));
    out.set("reasonCode", Json(static_cast<int64_t>(inspect.reason_code)));
    out.set("pipelineDurationNs", Json(static_cast<double>(inspect.pipeline_duration_ns)));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(telemetryExportPull:(double)telemetry
                  capacity:(double)capacity
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    size_t cap = capacity > 0 ? (size_t)capacity : 16384;
    std::vector<char> buffer(cap, '\0');
    ef_telemetry_export_result_t result;
    std::memset(&result, 0, sizeof result);
    result.struct_size = sizeof result;
    result.struct_version = EF_TELEMETRY_EXPORT_RESULT_VERSION;
    ef_status_t status = ef_telemetry_export_pull(HandleFrom<ef_telemetry_t>(telemetry), buffer.data(), buffer.size(), &result);
    if (status == EF_INVALID_ARGUMENT && result.bytes_written > buffer.size()) {
      buffer.assign(result.bytes_written + 1, '\0');
      std::memset(&result, 0, sizeof result);
      result.struct_size = sizeof result;
      result.struct_version = EF_TELEMETRY_EXPORT_RESULT_VERSION;
      status = ef_telemetry_export_pull(HandleFrom<ef_telemetry_t>(telemetry), buffer.data(), buffer.size(), &result);
    }
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("text", Json(status == EF_OK || status == EF_QUOTA ? std::string(buffer.data()) : std::string()));
    Json rj = Json::object();
    rj.set("recordsExported", Json(static_cast<int64_t>(result.records_exported)));
    rj.set("bytesWritten", Json(static_cast<int64_t>(result.bytes_written)));
    rj.set("recordsSkippedInvalid", Json(static_cast<int64_t>(result.records_skipped_invalid)));
    rj.set("rateLimited", Json(result.rate_limited != 0));
    rj.set("remainingEstimate", Json(static_cast<int64_t>(result.remaining_estimate)));
    rj.set("nextSequence", Json(static_cast<double>(result.next_sequence)));
    out.set("result", rj);
    if (status != EF_OK && status != EF_QUOTA) { RejectStatus(reject, status); return; }
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}
// ---------------------------------------------------------------------------
// M8 — contracts, allowlisted operations, predictor registry & resolution
// ---------------------------------------------------------------------------

RCT_EXPORT_METHOD(contractValidate:(NSString *)contractJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_contract_t contract;
    parseContractJson(Json::parse(ToStd(contractJson)), &contract);
    ef_contract_error_t error;
    initContractError(&error);
    const ef_status_t status = ef_contract_validate(&contract, &error);
    error.status = status;
    Json out = Json::object();
    out.set("valid", Json(status == EF_OK && error.code == EF_CONTRACT_ERROR_NONE));
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", contractErrorJson(error));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(contractDigest:(NSString *)contractJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_contract_t contract;
    parseContractJson(Json::parse(ToStd(contractJson)), &contract);
    ef_contract_error_t error;
    initContractError(&error);
    char digest[EF_CONTRACT_DIGEST_HEX + 1] = {0};
    const ef_status_t status = ef_contract_digest(&contract, digest, &error);
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("digest", Json(digest));
    out.set("error", contractErrorJson(error));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(contractSerialize:(NSString *)contractJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_contract_t contract;
    parseContractJson(Json::parse(ToStd(contractJson)), &contract);
    ef_contract_error_t error;
    initContractError(&error);
    std::vector<char> buffer(8192, '\0');
    size_t length = 0;
    ef_status_t status = ef_contract_serialize(&contract, buffer.data(), buffer.size(), &length, &error);
    if (status == EF_INVALID_ARGUMENT && length > buffer.size()) {
      buffer.assign(length + 1, '\0');
      initContractError(&error);
      status = ef_contract_serialize(&contract, buffer.data(), buffer.size(), &length, &error);
    }
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", contractErrorJson(error));
    out.set("text", Json(status == EF_OK ? std::string(buffer.data(), length) : std::string()));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(contractDeserialize:(NSString *)text
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const std::string source = ToStd(text);
    ef_contract_t contract;
    std::memset(&contract, 0, sizeof contract);
    contract.struct_size = sizeof contract;
    contract.struct_version = EF_CONTRACT_VERSION;
    ef_contract_error_t error;
    initContractError(&error);
    const ef_status_t status = ef_contract_deserialize(source.c_str(), source.size(), &contract, &error);
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", contractErrorJson(error));
    if (status == EF_OK) out.set("contract", contractJson(contract));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(contractValidateRuntime:(NSString *)contractJson
                  capabilitiesJson:(NSString *)capabilitiesJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_contract_t contract;
    parseContractJson(Json::parse(ToStd(contractJson)), &contract);
    ParsedRuntimeCapabilities caps(Json::parse(ToStd(capabilitiesJson)));
    ef_contract_error_t error;
    initContractError(&error);
    const ef_status_t status = ef_contract_validate_runtime(&contract, caps.get(), &error);
    error.status = status;
    Json out = Json::object();
    out.set("valid", Json(status == EF_OK && error.code == EF_CONTRACT_ERROR_NONE));
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", contractErrorJson(error));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(contractValidateValues:(NSString *)contractJson
                  valuesJson:(NSString *)valuesJson
                  outputsMode:(BOOL)outputsMode
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_contract_t contract;
    parseContractJson(Json::parse(ToStd(contractJson)), &contract);
    ParsedBoundValues values(Json::parse(ToStd(valuesJson)));
    ef_contract_error_t error;
    initContractError(&error);
    const ef_status_t status = outputsMode
        ? ef_contract_validate_outputs(&contract, values.bindings.empty() ? nullptr : values.bindings.data(),
                                       static_cast<uint32_t>(values.bindings.size()), &error)
        : ef_contract_validate_values(&contract, values.bindings.empty() ? nullptr : values.bindings.data(),
                                      static_cast<uint32_t>(values.bindings.size()), &error);
    error.status = status;
    Json out = Json::object();
    out.set("valid", Json(status == EF_OK && error.code == EF_CONTRACT_ERROR_NONE));
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", contractErrorJson(error));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(operationList:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    uint32_t count = 0;
    ef_status_t status = ef_operation_list(nullptr, 0, &count);
    std::vector<ef_operation_info_t> infos(count);
    for (auto &entry : infos) {
      std::memset(&entry, 0, sizeof entry);
      entry.struct_size = sizeof entry;
      entry.struct_version = EF_OPERATION_INFO_VERSION;
    }
    if (count > 0) status = ef_operation_list(infos.data(), count, &count);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    Json out = Json::object();
    Json list = Json::array();
    for (uint32_t i = 0; i < count && i < infos.size(); ++i) {
      Json o = Json::object();
      o.set("operationId", Json(infos[i].operation_id));
      o.set("operationVersion", Json(static_cast<double>(infos[i].operation_version)));
      o.set("declaredCopies", Json(static_cast<int64_t>(infos[i].declared_copies)));
      o.set("declaredAllocations", Json(static_cast<int64_t>(infos[i].declared_allocations)));
      o.set("flags", Json(static_cast<int64_t>(infos[i].flags)));
      list.push(o);
    }
    out.set("operations", list);
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(operationDescribe:(NSString *)operationId
                  operationVersion:(double)operationVersion
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const std::string id = ToStd(operationId);
    ef_operation_desc_t desc;
    std::memset(&desc, 0, sizeof desc);
    desc.struct_size = sizeof desc;
    desc.struct_version = EF_OPERATION_DESC_VERSION;
    ef_contract_error_t error;
    initContractError(&error);
    const ef_status_t status = ef_operation_describe(id.c_str(), (uint64_t)operationVersion, &desc, &error);
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", contractErrorJson(error));
    if (status == EF_OK) {
      Json d = Json::object();
      d.set("operationId", Json(desc.operation_id));
      d.set("operationVersion", Json(static_cast<double>(desc.operation_version)));
      d.set("declaredCopies", Json(static_cast<int64_t>(desc.declared_copies)));
      d.set("declaredAllocations", Json(static_cast<int64_t>(desc.declared_allocations)));
      d.set("maxResourceEstimateBytes", Json(static_cast<double>(desc.max_resource_estimate_bytes)));
      d.set("flags", Json(static_cast<int64_t>(desc.flags)));
      d.set("inputContract", contractJson(desc.input_contract));
      d.set("outputContract", contractJson(desc.output_contract));
      out.set("description", d);
    }
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(operationExecute:(NSString *)operationId
                  operationVersion:(double)operationVersion
                  inputsJson:(NSString *)inputsJson
                  outputContractJson:(NSString *)outputContractJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const std::string id = ToStd(operationId);
    ParsedBoundValues inputs(Json::parse(ToStd(inputsJson)));
    std::unique_ptr<ef_contract_t> required;
    if (outputContractJson != nil && outputContractJson.length > 0) {
      required.reset(new ef_contract_t);
      parseContractJson(Json::parse(ToStd(outputContractJson)), required.get());
    }
    ef_operation_output_t output;
    std::memset(&output, 0, sizeof output);
    output.struct_size = sizeof output;
    output.struct_version = EF_OPERATION_OUTPUT_VERSION;
    ef_contract_error_t error;
    initContractError(&error);
    const ef_status_t status = ef_operation_execute(
        id.c_str(), (uint64_t)operationVersion,
        inputs.bindings.empty() ? nullptr : inputs.bindings.data(),
        static_cast<uint32_t>(inputs.bindings.size()),
        required.get(), &output, &error);
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", contractErrorJson(error));
    if (status == EF_OK) {
      Json o = Json::object();
      o.set("dtype", Json(edgeflow::rnbridge::dtypeName(output.dtype)));
      o.set("rank", Json(static_cast<int64_t>(output.rank)));
      Json dims = Json::array();
      const uint32_t rank = std::min<uint32_t>(output.rank, EF_MAX_TENSOR_RANK);
      for (uint32_t i = 0; i < rank; ++i) dims.push(Json(static_cast<double>(output.dims[i])));
      o.set("dims", dims);
      o.set("layout", Json(layoutName(output.layout)));
      o.set("byteLength", Json(static_cast<double>(output.byte_length)));
      o.set("copies", Json(static_cast<int64_t>(output.copies)));
      o.set("bytesAllocated", Json(static_cast<double>(output.bytes_allocated)));
      o.set("estimatedBytes", Json(static_cast<double>(output.estimated_bytes)));
      if (output.buffer != nullptr) {
        const void *view = nullptr;
        size_t size = 0;
        if (ef_buf_data(output.buffer, &view, &size) == EF_OK) {
          o.set("dataBase64", Json(edgeflow::rnbridge::toBase64(static_cast<const uint8_t *>(view), size)));
        }
        ef_buf_release(output.buffer);
      }
      out.set("output", o);
    }
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(predictorRegistryCreate:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  ef_predictor_registry_t *registry = nullptr;
  ef_contract_error_t error;
  initContractError(&error);
  const ef_status_t status = ef_predictor_registry_create(&registry, &error);
  error.status = status;
  if (status != EF_OK) {
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", contractErrorJson(error));
    out.set("registry", Json(0.0));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
    return;
  }
  resolve(@(HandleTo(registry)));
}

RCT_EXPORT_METHOD(predictorRegistryDestroy:(double)registry
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  ef_predictor_registry_destroy(HandleFrom<ef_predictor_registry_t>(registry));
  resolve(nil);
}

RCT_EXPORT_METHOD(predictorRegistryRegisterProvider:(double)registry
                  providerJson:(NSString *)providerJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const Json j = Json::parse(ToStd(providerJson));
    ef_input_provider_info_t provider;
    std::memset(&provider, 0, sizeof provider);
    provider.struct_size = sizeof provider;
    provider.struct_version = EF_INPUT_PROVIDER_INFO_VERSION;
    edgeflow::rnbridge::copyFixed(provider.provider_id, sizeof provider.provider_id, j.require("providerId").asString());
    provider.provider_version = j.u64("providerVersion", 1);
    parseContractJson(j.require("outputContract"), &provider.output_contract);
    provider.flags = j.u32("flags", 0);
    ef_contract_error_t error;
    initContractError(&error);
    const ef_status_t status = ef_predictor_registry_register_provider(
        HandleFrom<ef_predictor_registry_t>(registry), &provider, &error);
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", contractErrorJson(error));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(predictorRegistryRegisterSpec:(double)registry
                  specJson:(NSString *)specJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    std::unique_ptr<ef_predictor_spec_t> spec(new ef_predictor_spec_t);
    parsePredictorSpec(Json::parse(ToStd(specJson)), spec.get());
    ef_contract_error_t error;
    initContractError(&error);
    const ef_status_t status = ef_predictor_registry_register_spec(
        HandleFrom<ef_predictor_registry_t>(registry), spec.get(), &error);
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", contractErrorJson(error));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(predictorRegistryLookup:(double)registry
                  predictorId:(NSString *)predictorId
                  predictorVersion:(double)predictorVersion
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const std::string id = ToStd(predictorId);
    std::unique_ptr<ef_predictor_spec_t> spec(new ef_predictor_spec_t);
    std::memset(spec.get(), 0, sizeof *spec);
    spec->struct_size = sizeof *spec;
    spec->struct_version = EF_PREDICTOR_SPEC_VERSION;
    ef_contract_error_t error;
    initContractError(&error);
    const ef_status_t status = ef_predictor_registry_lookup(
        HandleFrom<ef_predictor_registry_t>(registry), id.c_str(), (uint64_t)predictorVersion, spec.get(), &error);
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", contractErrorJson(error));
    if (status == EF_OK) out.set("spec", predictorSpecJson(*spec));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(predictorRegistryList:(double)registry
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    uint32_t count = 0;
    ef_status_t status = ef_predictor_registry_list(HandleFrom<ef_predictor_registry_t>(registry), nullptr, 0, &count);
    std::vector<ef_predictor_info_t> infos(count);
    for (auto &entry : infos) {
      std::memset(&entry, 0, sizeof entry);
      entry.struct_size = sizeof entry;
      entry.struct_version = EF_PREDICTOR_INFO_VERSION;
    }
    if (count > 0) status = ef_predictor_registry_list(HandleFrom<ef_predictor_registry_t>(registry), infos.data(), count, &count);
    if (status != EF_OK) { RejectStatus(reject, status); return; }
    Json out = Json::object();
    Json list = Json::array();
    for (uint32_t i = 0; i < count && i < infos.size(); ++i) {
      Json o = Json::object();
      o.set("predictorId", Json(infos[i].predictor_id));
      o.set("predictorVersion", Json(static_cast<double>(infos[i].predictor_version)));
      o.set("flags", Json(static_cast<int64_t>(infos[i].flags)));
      list.push(o);
    }
    out.set("predictors", list);
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(predictorResolve:(double)registry
                  predictorId:(NSString *)predictorId
                  predictorVersion:(double)predictorVersion
                  modelRegistry:(double)modelRegistry
                  capabilitiesJson:(NSString *)capabilitiesJson
                  verdictJson:(NSString *)verdictJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const std::string id = ToStd(predictorId);
    std::unique_ptr<ParsedRuntimeCapabilities> caps = OptionalRuntimeCaps(capabilitiesJson);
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
    if (verdictJson != nil && verdictJson.length > 0) {
      const Json vj = Json::parse(ToStd(verdictJson));
      verdict.struct_size = sizeof verdict;
      verdict.struct_version = EF_TRUST_VERDICT_VERSION;
      verdict.verdict = static_cast<ef_trust_verdict_t>(vj.i64("verdict", 0));
      edgeflow::rnbridge::copyFixed(verdict.publisher_id, sizeof verdict.publisher_id, vj.str("publisherId", ""));
      edgeflow::rnbridge::copyFixed(verdict.key_id, sizeof verdict.key_id, vj.str("keyId", ""));
      edgeflow::rnbridge::copyFixed(verdict.manifest_digest, sizeof verdict.manifest_digest, vj.str("manifestDigest", ""));
      edgeflow::rnbridge::copyFixed(verdict.metadata_digest, sizeof verdict.metadata_digest, vj.str("metadataDigest", ""));
      verdict.metadata_version = vj.u64("metadataVersion", 0);
      verdict.rollback_epoch = vj.u64("rollbackEpoch", 0);
      verdict.issued_at_unix = vj.i64("issuedAt", 0);
      verdict.expires_at_unix = vj.i64("expiresAt", 0);
      verdict.valid_signatures = vj.u32("validSignatures", 0);
      verdict.required_signatures = vj.u32("requiredSignatures", 0);
      edgeflow::rnbridge::copyFixed(verdict.reason, sizeof verdict.reason, vj.str("reason", ""));
      verdictPtr = &verdict;
    }
    ef_predictor_resolution_t resolution;
    std::memset(&resolution, 0, sizeof resolution);
    resolution.struct_size = sizeof resolution;
    resolution.struct_version = EF_PREDICTOR_RESOLUTION_VERSION;
    ef_contract_error_t error;
    initContractError(&error);
    const ef_status_t status = ef_predictor_resolve(
        HandleFrom<ef_predictor_registry_t>(registry), id.c_str(), (uint64_t)predictorVersion,
        HandleFrom<ef_model_registry_t>(modelRegistry), capsPtr, verdictPtr, &resolution, &error);
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", contractErrorJson(error));
    if (status == EF_OK) out.set("resolution", predictorResolutionJson(resolution));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(predictorCreateFromResolution:(double)engineHandle
                  modelRegistry:(double)modelRegistry
                  resolutionJson:(NSString *)resolutionJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    std::unique_ptr<ParsedPredictorResolution> parsed(
        new ParsedPredictorResolution(Json::parse(ToStd(resolutionJson))));
    ef_predictor_t *predictor = nullptr;
    ef_contract_error_t error;
    initContractError(&error);
    const ef_status_t status = ef_predictor_create_from_resolution(
        HandleFrom<ef_engine_t>(engineHandle), HandleFrom<ef_model_registry_t>(modelRegistry),
        &parsed->resolution, &predictor, &error);
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", contractErrorJson(error));
    out.set("predictor", Json(predictor != nullptr ? HandleTo(predictor) : 0.0));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(predictorSpecSerialize:(NSString *)specJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    std::unique_ptr<ef_predictor_spec_t> spec(new ef_predictor_spec_t);
    parsePredictorSpec(Json::parse(ToStd(specJson)), spec.get());
    ef_contract_error_t error;
    initContractError(&error);
    std::vector<char> buffer(16384, '\0');
    size_t length = 0;
    ef_status_t status = ef_predictor_spec_serialize(spec.get(), buffer.data(), buffer.size(), &length, &error);
    if (status == EF_INVALID_ARGUMENT && length > buffer.size()) {
      buffer.assign(length + 1, '\0');
      initContractError(&error);
      status = ef_predictor_spec_serialize(spec.get(), buffer.data(), buffer.size(), &length, &error);
    }
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", contractErrorJson(error));
    out.set("text", Json(status == EF_OK ? std::string(buffer.data(), length) : std::string()));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(predictorSpecDeserialize:(NSString *)text
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const std::string source = ToStd(text);
    std::unique_ptr<ef_predictor_spec_t> spec(new ef_predictor_spec_t);
    std::memset(spec.get(), 0, sizeof *spec);
    spec->struct_size = sizeof *spec;
    spec->struct_version = EF_PREDICTOR_SPEC_VERSION;
    ef_contract_error_t error;
    initContractError(&error);
    const ef_status_t status = ef_predictor_spec_deserialize(source.c_str(), source.size(), spec.get(), &error);
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", contractErrorJson(error));
    if (status == EF_OK) out.set("spec", predictorSpecJson(*spec));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}
// ---------------------------------------------------------------------------
// M9 — reliability: failure taxonomy, retries, breakers, fallback, adaptive
// ---------------------------------------------------------------------------

RCT_EXPORT_METHOD(reliabilityFailureClassify:(double)statusValue
                  contextJson:(NSString *)contextJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_failure_context_t context;
    std::memset(&context, 0, sizeof context);
    const ef_failure_context_t *ctxPtr = nullptr;
    if (contextJson != nil && contextJson.length > 0) {
      const Json c = Json::parse(ToStd(contextJson));
      context.struct_size = sizeof context;
      context.struct_version = EF_FAILURE_CONTEXT_VERSION;
      context.operation = c.u32("operation", 0);
      context.idempotency = c.u32("idempotency", 0);
      context.side_effects_possible = c.boolean("sideEffectsPossible", false) ? 1u : 0u;
      context.stable_code = c.u32("stableCode", 0);
      context.native_code = c.u32("nativeCode", 0);
      edgeflow::rnbridge::copyFixed(context.native_category, sizeof context.native_category, c.str("nativeCategory", ""));
      context.flags = c.u32("flags", 0);
      ctxPtr = &context;
    }
    ef_failure_info_t info;
    std::memset(&info, 0, sizeof info);
    info.struct_size = sizeof info;
    info.struct_version = EF_FAILURE_INFO_VERSION;
    ef_reliability_error_t error;
    initRelError(&error);
    const ef_status_t status = ef_failure_classify(static_cast<ef_status_t>(statusValue), ctxPtr, &info, &error);
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", relErrorJson(error));
    if (status == EF_OK) out.set("info", failureInfoJson(info));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(reliabilityRetryDecide:(NSString *)policyJson
                  failureJson:(NSString *)failureJson
                  stateJson:(NSString *)stateJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_retry_policy_t policy;
    parseRetryPolicy(Json::parse(ToStd(policyJson)), &policy);
    ef_failure_info_t failure;
    parseFailureInfo(Json::parse(ToStd(failureJson)), &failure);
    const Json sj = Json::parse(ToStd(stateJson));
    ef_retry_state_t state;
    std::memset(&state, 0, sizeof state);
    state.struct_size = sizeof state;
    state.struct_version = EF_RETRY_STATE_VERSION;
    state.attempts_done = sj.u32("attemptsDone", 0);
    state.cancelled = sj.boolean("cancelled", false) ? 1u : 0u;
    state.breaker_open = sj.boolean("breakerOpen", false) ? 1u : 0u;
    state.policy_version = sj.u32("policyVersion", policy.policy_version);
    state.elapsed_ns = sj.u64("elapsedNs", 0);
    ef_retry_decision_t decision;
    std::memset(&decision, 0, sizeof decision);
    decision.struct_size = sizeof decision;
    decision.struct_version = EF_RETRY_DECISION_VERSION;
    ef_reliability_error_t error;
    initRelError(&error);
    const ef_status_t status = ef_retry_decide(&policy, &failure, &state, &decision, &error);
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", relErrorJson(error));
    if (status == EF_OK) {
      Json d = Json::object();
      d.set("action", Json(static_cast<int64_t>(decision.action)));
      d.set("reason", Json(static_cast<int64_t>(decision.reason)));
      d.set("nextAttempt", Json(static_cast<int64_t>(decision.next_attempt)));
      d.set("backoffNs", Json(static_cast<double>(decision.backoff_ns)));
      d.set("retryAtOffsetNs", Json(static_cast<double>(decision.retry_at_offset_ns)));
      d.set("cleanupOwner", Json(static_cast<int64_t>(decision.cleanup_owner)));
      d.set("flags", Json(static_cast<int64_t>(decision.flags)));
      out.set("decision", d);
    }
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(reliabilityEngineCreate:(NSString *)configJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const Json c = Json::parse(ToStd(configJson));
    ef_reliability_engine_config_t config;
    std::memset(&config, 0, sizeof config);
    config.struct_size = sizeof config;
    config.struct_version = EF_RELIABILITY_ENGINE_CONFIG_VERSION;
    config.policy_version = c.u32("policyVersion", 1);
    config.failure_threshold = c.u32("failureThreshold", 3);
    config.failure_window_ns = c.u64("failureWindowNs", 0);
    config.cooldown_ns = c.u64("cooldownNs", 1000000000ull);
    config.half_open_probe_limit = c.u32("halfOpenProbeLimit", 1);
    config.half_open_successes_required = c.u32("halfOpenSuccessesRequired", 1);
    config.max_scopes = c.u32("maxScopes", 8);
    ef_reliability_engine_t *engine = nullptr;
    ef_reliability_error_t error;
    initRelError(&error);
    const ef_status_t status = ef_reliability_engine_create(&config, &engine, &error);
    error.status = status;
    if (status != EF_OK) {
      Json out = Json::object();
      out.set("status", Json(static_cast<int64_t>(status)));
      out.set("error", relErrorJson(error));
      out.set("engine", Json(0.0));
      resolve([NSString stringWithUTF8String:out.dump().c_str()]);
      return;
    }
    resolve(@(HandleTo(engine)));
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(reliabilityEngineDestroy:(double)engine
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  ef_reliability_engine_destroy(HandleFrom<ef_reliability_engine_t>(engine));
  resolve(nil);
}

RCT_EXPORT_METHOD(reliabilityEngineAllow:(double)engine
                  scopeKey:(NSString *)scopeKey
                  nowNs:(double)nowNs
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const std::string scope = ToStd(scopeKey);
    ef_breaker_decision_t decision;
    std::memset(&decision, 0, sizeof decision);
    decision.struct_size = sizeof decision;
    decision.struct_version = EF_BREAKER_DECISION_VERSION;
    ef_reliability_error_t error;
    initRelError(&error);
    const ef_status_t status = ef_reliability_engine_allow(
        HandleFrom<ef_reliability_engine_t>(engine), scope.c_str(), (uint64_t)nowNs, &decision, &error);
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", relErrorJson(error));
    if (status == EF_OK) {
      Json d = Json::object();
      d.set("state", Json(static_cast<int64_t>(decision.state)));
      d.set("allowed", Json(decision.allowed != 0));
      d.set("probe", Json(decision.probe != 0));
      d.set("transitioned", Json(decision.transitioned != 0));
      d.set("reason", Json(static_cast<int64_t>(decision.reason)));
      d.set("failureCount", Json(static_cast<int64_t>(decision.failure_count)));
      d.set("cooldownRemainingNs", Json(static_cast<double>(decision.cooldown_remaining_ns)));
      d.set("nextAllowedNs", Json(static_cast<double>(decision.next_allowed_ns)));
      out.set("decision", d);
    }
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(reliabilityEngineRecord:(double)engine
                  scopeKey:(NSString *)scopeKey
                  outcome:(double)outcome
                  nowNs:(double)nowNs
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const std::string scope = ToStd(scopeKey);
    ef_breaker_record_t record;
    std::memset(&record, 0, sizeof record);
    record.struct_size = sizeof record;
    record.struct_version = EF_BREAKER_RECORD_VERSION;
    ef_reliability_error_t error;
    initRelError(&error);
    const ef_status_t status = ef_reliability_engine_record(
        HandleFrom<ef_reliability_engine_t>(engine), scope.c_str(), (uint32_t)outcome, (uint64_t)nowNs, &record, &error);
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", relErrorJson(error));
    if (status == EF_OK) {
      Json r = Json::object();
      r.set("state", Json(static_cast<int64_t>(record.state)));
      r.set("transitioned", Json(record.transitioned != 0));
      r.set("reason", Json(static_cast<int64_t>(record.reason)));
      r.set("failureCount", Json(static_cast<int64_t>(record.failure_count)));
      r.set("probeSuccesses", Json(static_cast<int64_t>(record.probe_successes)));
      r.set("cooldownRemainingNs", Json(static_cast<double>(record.cooldown_remaining_ns)));
      out.set("record", r);
    }
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(reliabilityEngineBreaker:(double)engine
                  scopeKey:(NSString *)scopeKey
                  reset:(BOOL)reset
                  nowNs:(double)nowNs
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const std::string scope = ToStd(scopeKey);
    ef_breaker_info_t info;
    std::memset(&info, 0, sizeof info);
    info.struct_size = sizeof info;
    info.struct_version = EF_BREAKER_INFO_VERSION;
    ef_reliability_error_t error;
    initRelError(&error);
    const ef_status_t status = reset
        ? ef_reliability_engine_reset_breaker(HandleFrom<ef_reliability_engine_t>(engine), scope.c_str(), (uint64_t)nowNs, &info, &error)
        : ef_reliability_engine_get_breaker(HandleFrom<ef_reliability_engine_t>(engine), scope.c_str(), &info, &error);
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", relErrorJson(error));
    if (status == EF_OK) {
      Json i = Json::object();
      i.set("state", Json(static_cast<int64_t>(info.state)));
      i.set("failureCount", Json(static_cast<int64_t>(info.failure_count)));
      i.set("probeSuccesses", Json(static_cast<int64_t>(info.probe_successes)));
      i.set("probesInFlight", Json(static_cast<int64_t>(info.probes_in_flight)));
      i.set("openedAtNs", Json(static_cast<double>(info.opened_at_ns)));
      i.set("cooldownUntilNs", Json(static_cast<double>(info.cooldown_until_ns)));
      i.set("policyVersion", Json(static_cast<int64_t>(info.policy_version)));
      out.set("info", i);
    }
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(reliabilityFallbackDecide:(NSString *)policyJson
                  candidatesJson:(NSString *)candidatesJson
                  contextJson:(NSString *)contextJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_fallback_policy_t policy;
    parseFallbackPolicy(Json::parse(ToStd(policyJson)), &policy);
    const auto &items = Json::parse(ToStd(candidatesJson)).items();
    if (items.size() > EF_RELIABILITY_MAX_LADDER) throw edgeflow::rnbridge::JsonError("fallback: ladder too long");
    std::vector<ef_fallback_candidate_t> candidates(items.size());
    for (size_t i = 0; i < items.size(); ++i) {
      const Json &c = items[i];
      ef_fallback_candidate_t &dst = candidates[i];
      std::memset(&dst, 0, sizeof dst);
      dst.struct_size = sizeof dst;
      dst.struct_version = EF_FALLBACK_CANDIDATE_VERSION;
      edgeflow::rnbridge::copyFixed(dst.step_id, sizeof dst.step_id, c.require("stepId").asString());
      dst.step_kind = c.u32("stepKind", 0);
      edgeflow::rnbridge::copyFixed(dst.model_id, sizeof dst.model_id, c.require("modelId").asString());
      dst.model_version = c.i64("modelVersion", 0);
      edgeflow::rnbridge::copyFixed(dst.variant, sizeof dst.variant, c.str("variant", ""));
      edgeflow::rnbridge::copyFixed(dst.manifest_digest, sizeof dst.manifest_digest, c.str("manifestDigest", ""));
      edgeflow::rnbridge::copyFixed(dst.runtime_id, sizeof dst.runtime_id, c.str("runtimeId", ""));
      edgeflow::rnbridge::copyFixed(dst.backend, sizeof dst.backend, c.str("backend", ""));
      edgeflow::rnbridge::copyFixed(dst.precision, sizeof dst.precision, c.str("precision", ""));
      dst.compatible = c.u32("compatible", 0);
      dst.trusted = c.boolean("trusted", false) ? 1u : 0u;
      dst.contract_matches = c.boolean("contractMatches", false) ? 1u : 0u;
      dst.available = c.boolean("available", false) ? 1u : 0u;
      dst.stale_snapshot = c.boolean("staleSnapshot", false) ? 1u : 0u;
      dst.semantic_change = c.boolean("semanticChange", false) ? 1u : 0u;
      dst.quality_rank = c.u32("qualityRank", 0);
      dst.flags = c.u32("flags", 0);
    }
    const Json cj = Json::parse(ToStd(contextJson));
    ef_fallback_context_t context;
    std::memset(&context, 0, sizeof context);
    context.struct_size = sizeof context;
    context.struct_version = EF_FALLBACK_CONTEXT_VERSION;
    context.trigger = cj.u32("trigger", EF_FALLBACK_TRIGGER_UNSUPPORTED);
    context.trigger_status = static_cast<ef_status_t>(cj.i64("triggerStatus", 0));
    context.trigger_failure_class = cj.u32("triggerFailureClass", 0);
    ef_fallback_decision_t decision;
    std::memset(&decision, 0, sizeof decision);
    decision.struct_size = sizeof decision;
    decision.struct_version = EF_FALLBACK_DECISION_VERSION;
    ef_reliability_error_t error;
    initRelError(&error);
    const ef_status_t status = ef_fallback_decide(
        &policy, candidates.empty() ? nullptr : candidates.data(), static_cast<uint32_t>(candidates.size()), &context, &decision, &error);
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", relErrorJson(error));
    if (status == EF_OK) {
      Json d = Json::object();
      d.set("selected", Json(decision.selected != 0));
      d.set("selectedIndex", Json(static_cast<int64_t>(decision.selected_index)));
      d.set("reason", Json(static_cast<int64_t>(decision.reason)));
      d.set("stepId", Json(decision.step_id));
      d.set("stepKind", Json(static_cast<int64_t>(decision.step_kind)));
      d.set("modelId", Json(decision.model_id));
      d.set("modelVersion", Json(decision.model_version));
      d.set("variant", Json(decision.variant));
      d.set("manifestDigest", Json(decision.manifest_digest));
      d.set("runtimeId", Json(decision.runtime_id));
      d.set("backend", Json(decision.backend));
      d.set("precision", Json(decision.precision));
      d.set("semanticChange", Json(decision.semantic_change != 0));
      d.set("qualityRank", Json(static_cast<int64_t>(decision.quality_rank)));
      d.set("trigger", Json(static_cast<int64_t>(decision.trigger)));
      d.set("triggerStatus", Json(static_cast<int64_t>(decision.trigger_status)));
      d.set("triggerFailureClass", Json(static_cast<int64_t>(decision.trigger_failure_class)));
      d.set("rejectedCount", Json(static_cast<int64_t>(decision.rejected_count)));
      Json indices = Json::array();
      Json reasons = Json::array();
      for (uint32_t i = 0; i < decision.rejected_count && i < EF_RELIABILITY_MAX_LADDER; ++i) {
        indices.push(Json(static_cast<int64_t>(decision.rejected_indices[i])));
        reasons.push(Json(static_cast<int64_t>(decision.rejected_reasons[i])));
      }
      d.set("rejectedIndices", indices);
      d.set("rejectedReasons", reasons);
      d.set("flags", Json(static_cast<int64_t>(decision.flags)));
      out.set("decision", d);
    }
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(reliabilityFallbackRecovery:(NSString *)policyJson
                  currentSelectedIndex:(double)currentSelectedIndex
                  preferredEligible:(BOOL)preferredEligible
                  eligibleSinceNs:(double)eligibleSinceNs
                  nowNs:(double)nowNs
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_fallback_policy_t policy;
    parseFallbackPolicy(Json::parse(ToStd(policyJson)), &policy);
    ef_fallback_recovery_decision_t decision;
    std::memset(&decision, 0, sizeof decision);
    decision.struct_size = sizeof decision;
    decision.struct_version = EF_FALLBACK_RECOVERY_DECISION_VERSION;
    ef_reliability_error_t error;
    initRelError(&error);
    const ef_status_t status = ef_fallback_recovery_decide(
        &policy, (uint32_t)currentSelectedIndex, preferredEligible ? 1u : 0u, (uint64_t)eligibleSinceNs, (uint64_t)nowNs, &decision, &error);
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", relErrorJson(error));
    if (status == EF_OK) {
      Json d = Json::object();
      d.set("restorePreferred", Json(decision.restore_preferred != 0));
      d.set("keepCurrent", Json(decision.keep_current != 0));
      d.set("reason", Json(static_cast<int64_t>(decision.reason)));
      d.set("dwellRemainingNs", Json(static_cast<double>(decision.dwell_remaining_ns)));
      out.set("decision", d);
    }
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(reliabilityAdaptiveEvaluate:(NSString *)policyJson
                  snapshotJson:(NSString *)snapshotJson
                  stateJson:(NSString *)stateJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_adaptive_policy_t policy;
    parseAdaptivePolicy(Json::parse(ToStd(policyJson)), &policy);
    const Json sj = Json::parse(ToStd(snapshotJson));
    ef_adaptive_snapshot_t snapshot;
    std::memset(&snapshot, 0, sizeof snapshot);
    snapshot.struct_size = sizeof snapshot;
    snapshot.struct_version = EF_ADAPTIVE_SNAPSHOT_VERSION;
    snapshot.timestamp_monotonic_ns = sj.u64("timestampMonotonicNs", 0);
    snapshot.workload_class = sj.u32("workloadClass", 0);
    snapshot.window_ns = sj.u64("windowNs", 1);
    parseAdaptiveSignal(sj.require("thermal"), &snapshot.thermal);
    parseAdaptiveSignal(sj.require("queueLatency"), &snapshot.queue_latency);
    parseAdaptiveSignal(sj.require("admissionPressure"), &snapshot.admission_pressure);
    parseAdaptiveSignal(sj.require("memoryPressure"), &snapshot.memory_pressure);
    const Json stj = Json::parse(ToStd(stateJson));
    ef_adaptive_state_t state;
    std::memset(&state, 0, sizeof state);
    state.struct_size = sizeof state;
    state.struct_version = EF_ADAPTIVE_STATE_VERSION;
    state.policy_version = stj.u32("policyVersion", policy.policy_version);
    state.level = stj.u32("level", 0);
    state.level_since_ns = stj.u64("levelSinceNs", 0);
    state.pending_level = stj.u32("pendingLevel", 0);
    state.pending_since_valid = stj.boolean("pendingSinceValid", false) ? 1u : 0u;
    state.pending_since_ns = stj.u64("pendingSinceNs", 0);
    state.last_snapshot_ns = stj.u64("lastSnapshotNs", 0);
    state.sequence = stj.u32("sequence", 0);
    ef_adaptive_decision_t decision;
    std::memset(&decision, 0, sizeof decision);
    decision.struct_size = sizeof decision;
    decision.struct_version = EF_ADAPTIVE_DECISION_VERSION;
    ef_reliability_error_t error;
    initRelError(&error);
    const ef_status_t status = ef_adaptive_evaluate(&policy, &snapshot, &state, &decision, &error);
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", relErrorJson(error));
    if (status == EF_OK) {
      Json d = Json::object();
      d.set("action", Json(static_cast<int64_t>(decision.action)));
      d.set("currentLevel", Json(static_cast<int64_t>(decision.current_level)));
      d.set("proposedLevel", Json(static_cast<int64_t>(decision.proposed_level)));
      d.set("backgroundConcurrency", Json(static_cast<int64_t>(decision.background_concurrency)));
      d.set("deferBestEffort", Json(decision.defer_best_effort != 0));
      d.set("transitioned", Json(decision.transitioned != 0));
      d.set("reason", Json(static_cast<int64_t>(decision.reason)));
      d.set("flags", Json(static_cast<int64_t>(decision.flags)));
      d.set("dwellRemainingNs", Json(static_cast<double>(decision.dwell_remaining_ns)));
      d.set("policyVersion", Json(static_cast<int64_t>(decision.policy_version)));
      d.set("nextState", adaptiveStateJson(decision.next_state));
      out.set("decision", d);
    }
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(reliabilityPublishAttempt:(NSString *)eventJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const Json j = Json::parse(ToStd(eventJson));
    ef_reliability_attempt_event_t event;
    std::memset(&event, 0, sizeof event);
    event.struct_size = sizeof event;
    event.struct_version = EF_RELIABILITY_ATTEMPT_EVENT_VERSION;
    event.kind = j.u32("kind", 1);
    event.action = j.u32("action", 0);
    event.reason = j.u32("reason", 0);
    event.failure_class = j.u32("failureClass", 0);
    event.attempts_done = j.u32("attemptsDone", 0);
    event.status = static_cast<ef_status_t>(j.i64("status", 0));
    event.run_id = j.u64("runId", 0);
    event.trace_id = j.u64("traceId", 0);
    event.span_id = j.u64("spanId", 0);
    event.parent_span_id = j.u64("parentSpanId", 0);
    event.node_id = j.u64("nodeId", 0);
    event.task_id = j.u64("taskId", 0);
    event.session_id = j.u64("sessionId", 0);
    event.duration_ns = j.u32("durationNs", 0);
    edgeflow::rnbridge::copyFixed(event.model_digest, sizeof event.model_digest, j.str("modelDigest", ""));
    edgeflow::rnbridge::copyFixed(event.runtime_id, sizeof event.runtime_id, j.str("runtimeId", ""));
    edgeflow::rnbridge::copyFixed(event.runtime_build, sizeof event.runtime_build, j.str("runtimeBuild", ""));
    ef_reliability_error_t error;
    initRelError(&error);
    const ef_status_t status = ef_reliability_publish_attempt(&event, &error);
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", relErrorJson(error));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}
// ---------------------------------------------------------------------------
// M10 — generic bounded stream, packets, source lifecycle and stream processor
// ---------------------------------------------------------------------------

RCT_EXPORT_METHOD(streamCreate:(NSString *)configJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const Json c = Json::parse(ToStd(configJson));
    ef_stream_config_t config;
    std::memset(&config, 0, sizeof config);
    config.struct_size = sizeof config;
    config.struct_version = EF_STREAM_CONFIG_VERSION;
    edgeflow::rnbridge::copyFixed(config.stream_id, sizeof config.stream_id, c.require("streamId").asString());
    edgeflow::rnbridge::copyFixed(config.source_id, sizeof config.source_id, c.require("sourceId").asString());
    const auto &edges = c.arrayField("edges");
    if (edges.empty() || edges.size() > EF_STREAM_MAX_EDGES) throw edgeflow::rnbridge::JsonError("stream: edges must contain 1..4 entries");
    config.edge_count = static_cast<uint32_t>(edges.size());
    for (size_t i = 0; i < edges.size(); ++i) {
      const Json &src = edges[i];
      ef_stream_edge_config_t &dst = config.edges[i];
      std::memset(&dst, 0, sizeof dst);
      dst.struct_size = sizeof dst;
      dst.struct_version = EF_STREAM_EDGE_CONFIG_VERSION;
      edgeflow::rnbridge::copyFixed(dst.edge_id, sizeof dst.edge_id, src.require("edgeId").asString());
      dst.capacity_items = src.u32("capacityItems", 2);
      dst.capacity_bytes = src.u64("capacityBytes", 0);
      dst.policy = src.u32("policy", EF_STREAM_POLICY_LATEST_ONLY);
      dst.topology = src.u32("topology", EF_STREAM_TOPOLOGY_SPSC);
      dst.producer_may_block = src.boolean("producerMayBlock", false) ? 1u : 0u;
      dst.max_packet_bytes = src.u32("maxPacketBytes", 0);
      dst.flags = src.u32("flags", 0);
    }
    ef_stream_t *stream = nullptr;
    ef_stream_error_t error;
    initStreamError(&error);
    const ef_status_t status = ef_stream_create(&config, &stream, &error);
    error.status = status;
    if (status != EF_OK) {
      Json out = Json::object();
      out.set("status", Json(static_cast<int64_t>(status)));
      out.set("error", streamErrorJson(error));
      out.set("stream", Json(0.0));
      resolve([NSString stringWithUTF8String:out.dump().c_str()]);
      return;
    }
    resolve(@(HandleTo(stream)));
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(streamDestroy:(double)stream
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  ef_stream_destroy(HandleFrom<ef_stream_t>(stream));
  resolve(nil);
}

RCT_EXPORT_METHOD(streamSourceCommand:(double)stream
                  command:(double)command
                  nowMonotonicNs:(double)nowMonotonicNs
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  ef_stream_source_result_t result;
  std::memset(&result, 0, sizeof result);
  result.struct_size = sizeof result;
  result.struct_version = EF_STREAM_SOURCE_RESULT_VERSION;
  ef_stream_error_t error;
  initStreamError(&error);
  const ef_status_t status = ef_stream_source_command(
      HandleFrom<ef_stream_t>(stream), (uint32_t)command, (uint64_t)nowMonotonicNs, &result, &error);
  error.status = status;
  Json out = Json::object();
  out.set("status", Json(static_cast<int64_t>(status)));
  out.set("error", streamErrorJson(error));
  if (status == EF_OK) out.set("result", sourceResultJson(result));
  resolve([NSString stringWithUTF8String:out.dump().c_str()]);
}

RCT_EXPORT_METHOD(streamSourceEvent:(double)stream
                  event:(double)event
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  ef_stream_source_result_t result;
  std::memset(&result, 0, sizeof result);
  result.struct_size = sizeof result;
  result.struct_version = EF_STREAM_SOURCE_RESULT_VERSION;
  ef_stream_error_t error;
  initStreamError(&error);
  const ef_status_t status = ef_stream_source_event(HandleFrom<ef_stream_t>(stream), (uint32_t)event, &result, &error);
  error.status = status;
  Json out = Json::object();
  out.set("status", Json(static_cast<int64_t>(status)));
  out.set("error", streamErrorJson(error));
  if (status == EF_OK) out.set("result", sourceResultJson(result));
  resolve([NSString stringWithUTF8String:out.dump().c_str()]);
}

RCT_EXPORT_METHOD(streamSourceState:(double)stream
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  ef_stream_source_state_t state;
  std::memset(&state, 0, sizeof state);
  state.struct_size = sizeof state;
  state.struct_version = EF_STREAM_SOURCE_STATE_VERSION;
  ef_stream_error_t error;
  initStreamError(&error);
  const ef_status_t status = ef_stream_source_state(HandleFrom<ef_stream_t>(stream), &state, &error);
  error.status = status;
  Json out = Json::object();
  out.set("status", Json(static_cast<int64_t>(status)));
  out.set("error", streamErrorJson(error));
  if (status == EF_OK) {
    Json s = Json::object();
    s.set("state", Json(static_cast<int64_t>(state.state)));
    s.set("lastEvent", Json(static_cast<int64_t>(state.last_event)));
    s.set("generation", Json(static_cast<double>(state.generation)));
    s.set("lastSequence", Json(static_cast<double>(state.last_sequence)));
    s.set("sequenceValid", Json(state.sequence_valid != 0));
    out.set("state", s);
  }
  resolve([NSString stringWithUTF8String:out.dump().c_str()]);
}

RCT_EXPORT_METHOD(streamPush:(double)stream
                  pushJson:(NSString *)pushJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const Json j = Json::parse(ToStd(pushJson));
    ef_stream_push_t push;
    std::memset(&push, 0, sizeof push);
    push.struct_size = sizeof push;
    push.struct_version = EF_STREAM_PUSH_VERSION;
    edgeflow::rnbridge::copyFixed(push.stream_id, sizeof push.stream_id, j.str("streamId", ""));
    edgeflow::rnbridge::copyFixed(push.source_id, sizeof push.source_id, j.str("sourceId", ""));
    edgeflow::rnbridge::copyFixed(push.edge_id, sizeof push.edge_id, j.require("edgeId").asString());
    push.generation = j.u64("generation", 0);
    push.sequence = j.u64("sequence", 0);
    edgeflow::rnbridge::copyFixed(push.clock_id, sizeof push.clock_id, j.str("clockId", "host-monotonic"));
    push.source_timestamp_ns = j.u64("sourceTimestampNs", 0);
    push.timestamp_mapping_valid = j.boolean("timestampMappingValid", false) ? 1u : 0u;
    push.clock_mapping_method = j.u32("clockMappingMethod", 0);
    push.clock_mapping_offset_ns = j.u64("clockMappingOffsetNs", 0);
    push.clock_mapping_uncertainty_ns = j.u64("clockMappingUncertaintyNs", 0);
    push.clock_mapping_age_ns = j.u64("clockMappingAgeNs", 0);
    push.mapped_monotonic_ns = j.u64("mappedMonotonicNs", 0);
    push.payload_dtype = j.u32("payloadDtype", EF_DTYPE_FLOAT32);
    push.payload_layout = j.u32("payloadLayout", EF_CONTRACT_LAYOUT_FLAT);
    const auto &dims = j.arrayField("payloadDims");
    if (dims.size() > EF_STREAM_MAX_DIMENSIONS) throw edgeflow::rnbridge::JsonError("stream push: payloadDims too long");
    push.payload_rank = static_cast<uint32_t>(dims.size());
    for (size_t i = 0; i < dims.size(); ++i) push.payload_dims[i] = static_cast<uint64_t>(dims[i].asI64());
    std::vector<uint8_t> bytes = edgeflow::rnbridge::fromBase64(j.str("payloadDataBase64", ""), "stream.payload");
    push.payload_data = bytes.empty() ? nullptr : bytes.data();
    push.payload_bytes = bytes.size();
    edgeflow::rnbridge::copyFixed(push.contract_digest, sizeof push.contract_digest, j.str("contractDigest", ""));
    push.packet_flags = j.u32("packetFlags", 0);
    push.deadline_valid = j.boolean("deadlineValid", false) ? 1u : 0u;
    push.deadline_monotonic_ns = j.u64("deadlineMonotonicNs", 0);
    push.now_monotonic_ns = j.u64("nowMonotonicNs", 0);
    ef_stream_packet_t packet;
    std::memset(&packet, 0, sizeof packet);
    packet.struct_size = sizeof packet;
    packet.struct_version = EF_STREAM_PACKET_VERSION;
    ef_stream_error_t error;
    initStreamError(&error);
    const ef_status_t status = ef_stream_push(HandleFrom<ef_stream_t>(stream), &push, &packet, &error);
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", streamErrorJson(error));
    if (status == EF_OK) out.set("packet", streamPacketJson(packet));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(streamPop:(double)stream
                  edgeId:(NSString *)edgeId
                  nowMonotonicNs:(double)nowMonotonicNs
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const std::string edge = ToStd(edgeId);
    ef_stream_packet_t packet;
    std::memset(&packet, 0, sizeof packet);
    packet.struct_size = sizeof packet;
    packet.struct_version = EF_STREAM_PACKET_VERSION;
    ef_stream_error_t error;
    initStreamError(&error);
    const ef_status_t status = ef_stream_pop(
        HandleFrom<ef_stream_t>(stream), edge.c_str(), (uint64_t)nowMonotonicNs, &packet, &error);
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", streamErrorJson(error));
    if (status == EF_OK) out.set("packet", streamPacketJson(packet));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(streamPayloadView:(double)stream
                  payloadToken:(double)payloadToken
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  const void *data = nullptr;
  uint64_t size = 0;
  ef_stream_error_t error;
  initStreamError(&error);
  const ef_status_t status = ef_stream_payload_view(
      HandleFrom<ef_stream_t>(stream), (uint64_t)payloadToken, &data, &size, &error);
  error.status = status;
  Json out = Json::object();
  out.set("status", Json(static_cast<int64_t>(status)));
  out.set("error", streamErrorJson(error));
  if (status == EF_OK) {
    out.set("size", Json(static_cast<double>(size)));
    out.set("dataBase64", Json(edgeflow::rnbridge::toBase64(static_cast<const uint8_t *>(data), size)));
  }
  resolve([NSString stringWithUTF8String:out.dump().c_str()]);
}

RCT_EXPORT_METHOD(streamPacketRelease:(double)stream
                  payloadToken:(double)payloadToken
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  ef_stream_error_t error;
  initStreamError(&error);
  const ef_status_t status = ef_stream_packet_release(HandleFrom<ef_stream_t>(stream), (uint64_t)payloadToken, &error);
  error.status = status;
  Json out = Json::object();
  out.set("status", Json(static_cast<int64_t>(status)));
  out.set("error", streamErrorJson(error));
  resolve([NSString stringWithUTF8String:out.dump().c_str()]);
}

RCT_EXPORT_METHOD(streamPacketSerialize:(NSString *)packetJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_stream_packet_t packet;
    parseStreamPacket(Json::parse(ToStd(packetJson)), &packet);
    std::vector<char> buffer(4096, '\0');
    size_t length = 0;
    ef_stream_error_t error;
    initStreamError(&error);
    ef_status_t status = ef_stream_packet_serialize(&packet, buffer.data(), buffer.size(), &length, &error);
    if (status == EF_INVALID_ARGUMENT && length > buffer.size()) {
      buffer.assign(length + 1, '\0');
      initStreamError(&error);
      status = ef_stream_packet_serialize(&packet, buffer.data(), buffer.size(), &length, &error);
    }
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", streamErrorJson(error));
    out.set("text", Json(status == EF_OK ? std::string(buffer.data(), length) : std::string()));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(streamPacketDeserialize:(NSString *)text
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const std::string source = ToStd(text);
    ef_stream_packet_t packet;
    std::memset(&packet, 0, sizeof packet);
    packet.struct_size = sizeof packet;
    packet.struct_version = EF_STREAM_PACKET_VERSION;
    ef_stream_error_t error;
    initStreamError(&error);
    const ef_status_t status = ef_stream_packet_deserialize(source.c_str(), source.size(), &packet, &error);
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", streamErrorJson(error));
    if (status == EF_OK) out.set("packet", streamPacketJson(packet));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(streamEdgeStats:(double)stream
                  edgeId:(NSString *)edgeId
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const std::string edge = ToStd(edgeId);
    ef_stream_stats_t stats;
    std::memset(&stats, 0, sizeof stats);
    stats.struct_size = sizeof stats;
    stats.struct_version = EF_STREAM_STATS_VERSION;
    ef_stream_error_t error;
    initStreamError(&error);
    const ef_status_t status = ef_stream_edge_stats(HandleFrom<ef_stream_t>(stream), edge.c_str(), &stats, &error);
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", streamErrorJson(error));
    if (status == EF_OK) out.set("stats", streamStatsJson(stats));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(streamEdgeDrain:(double)stream
                  edgeId:(NSString *)edgeId
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const std::string edge = ToStd(edgeId);
    uint32_t dropped = 0;
    ef_stream_error_t error;
    initStreamError(&error);
    const ef_status_t status = ef_stream_edge_drain(HandleFrom<ef_stream_t>(stream), edge.c_str(), &dropped, &error);
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", streamErrorJson(error));
    out.set("dropped", Json(static_cast<int64_t>(dropped)));
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(streamProcessorCreate:(NSString *)configJson
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    const Json c = Json::parse(ToStd(configJson));
    ef_stream_processor_config_t config;
    std::memset(&config, 0, sizeof config);
    config.struct_size = sizeof config;
    config.struct_version = EF_STREAM_PROCESSOR_CONFIG_VERSION;
    config.stream = HandleFrom<ef_stream_t>(c.require("stream").asNumber());
    edgeflow::rnbridge::copyFixed(config.edge_id, sizeof config.edge_id, c.require("edgeId").asString());
    config.plan = HandleFrom<ef_pipeline_plan_t>(c.require("plan").asNumber());
    config.scheduler = HandleFrom<ef_scheduler_t>(c.require("scheduler").asNumber());
    config.input_node_id = c.u32("inputNodeId", 1);
    edgeflow::rnbridge::copyFixed(config.input_port_id, sizeof config.input_port_id, c.str("inputPortId", "in"));
    config.max_inflight = c.u32("maxInflight", 1);
    config.max_outputs = c.u32("maxOutputs", 1);
    config.max_output_bytes = c.u64("maxOutputBytes", 1ull << 20);
    config.output_policy = c.u32("outputPolicy", EF_STREAM_POLICY_PRESERVE_ALL_REJECT_NEW);
    config.flags = c.u32("flags", 0);
    ef_stream_processor_t *processor = nullptr;
    ef_stream_error_t error;
    initStreamError(&error);
    const ef_status_t status = ef_stream_processor_create(&config, &processor, &error);
    error.status = status;
    if (status != EF_OK) {
      Json out = Json::object();
      out.set("status", Json(static_cast<int64_t>(status)));
      out.set("error", streamErrorJson(error));
      out.set("processor", Json(0.0));
      resolve([NSString stringWithUTF8String:out.dump().c_str()]);
      return;
    }
    resolve(@(HandleTo(processor)));
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(streamProcessorDestroy:(double)processor
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  ef_stream_processor_destroy(HandleFrom<ef_stream_processor_t>(processor));
  resolve(nil);
}

RCT_EXPORT_METHOD(streamProcessPoll:(double)processor
                  nowMonotonicNs:(double)nowMonotonicNs
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  ef_stream_process_outcome_t outcome;
  std::memset(&outcome, 0, sizeof outcome);
  outcome.struct_size = sizeof outcome;
  outcome.struct_version = EF_STREAM_PROCESS_OUTCOME_VERSION;
  ef_stream_error_t error;
  initStreamError(&error);
  const ef_status_t status = ef_stream_process_poll(
      HandleFrom<ef_stream_processor_t>(processor), (uint64_t)nowMonotonicNs, &outcome, &error);
  error.status = status;
  Json out = Json::object();
  out.set("status", Json(static_cast<int64_t>(status)));
  out.set("error", streamErrorJson(error));
  if (status == EF_OK) {
    Json o = Json::object();
    o.set("processed", Json(outcome.processed != 0));
    o.set("sequence", Json(static_cast<double>(outcome.sequence)));
    o.set("generation", Json(static_cast<double>(outcome.generation)));
    o.set("runStatus", Json(static_cast<int64_t>(outcome.run_status)));
    o.set("outputsQueued", Json(static_cast<int64_t>(outcome.outputs_queued)));
    o.set("staleDropped", Json(static_cast<int64_t>(outcome.stale_dropped)));
    out.set("outcome", o);
  }
  resolve([NSString stringWithUTF8String:out.dump().c_str()]);
}

RCT_EXPORT_METHOD(streamResultPop:(double)processor
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  try {
    ef_stream_result_t result;
    std::memset(&result, 0, sizeof result);
    result.struct_size = sizeof result;
    result.struct_version = EF_STREAM_RESULT_VERSION;
    ef_stream_error_t error;
    initStreamError(&error);
    const ef_status_t status = ef_stream_result_pop(HandleFrom<ef_stream_processor_t>(processor), &result, &error);
    error.status = status;
    Json out = Json::object();
    out.set("status", Json(static_cast<int64_t>(status)));
    out.set("error", streamErrorJson(error));
    if (status == EF_OK) {
      Json r = Json::object();
      r.set("generation", Json(static_cast<double>(result.generation)));
      r.set("sequence", Json(static_cast<double>(result.sequence)));
      r.set("sourceTimestampNs", Json(static_cast<double>(result.source_timestamp_ns)));
      r.set("outputCount", Json(static_cast<int64_t>(result.output_count)));
      r.set("outputBytes", Json(static_cast<double>(result.output_bytes)));
      Json outputs = Json::array();
      for (uint32_t i = 0; i < result.output_count && i < EF_STREAM_MAX_OUTPUTS; ++i) {
        ef_buf_t *buf = result.outputs[i];
        if (buf == nullptr) continue;
        const void *view = nullptr;
        size_t size = 0;
        if (ef_buf_data(buf, &view, &size) == EF_OK) {
          Json item = Json::object();
          item.set("dataBase64", Json(edgeflow::rnbridge::toBase64(static_cast<const uint8_t *>(view), size)));
          item.set("byteLength", Json(static_cast<double>(size)));
          outputs.push(item);
        }
        ef_buf_release(buf);
      }
      r.set("outputs", outputs);
      out.set("result", r);
    }
    resolve([NSString stringWithUTF8String:out.dump().c_str()]);
  } catch (const std::exception &e) {
    RejectException(reject, e.what());
  }
}

RCT_EXPORT_METHOD(streamProcessorStatsGet:(double)processor
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  EnsureRuntime();
  ef_stream_processor_stats_t stats;
  std::memset(&stats, 0, sizeof stats);
  stats.struct_size = sizeof stats;
  stats.struct_version = EF_STREAM_PROCESSOR_STATS_VERSION;
  ef_stream_error_t error;
  initStreamError(&error);
  const ef_status_t status = ef_stream_processor_stats_get(HandleFrom<ef_stream_processor_t>(processor), &stats, &error);
  error.status = status;
  Json out = Json::object();
  out.set("status", Json(static_cast<int64_t>(status)));
  out.set("error", streamErrorJson(error));
  if (status == EF_OK) {
    Json s = Json::object();
    s.set("inflight", Json(static_cast<int64_t>(stats.inflight)));
    s.set("outputItems", Json(static_cast<int64_t>(stats.output_items)));
    s.set("outputBytes", Json(static_cast<double>(stats.output_bytes)));
    s.set("processedPackets", Json(static_cast<double>(stats.processed_packets)));
    s.set("staleResultsDropped", Json(static_cast<double>(stats.stale_results_dropped)));
    s.set("schedulerRejected", Json(static_cast<double>(stats.scheduler_rejected)));
    s.set("runFailures", Json(static_cast<double>(stats.run_failures)));
    s.set("outputsDropped", Json(static_cast<double>(stats.outputs_dropped)));
    s.set("outputsRejected", Json(static_cast<double>(stats.outputs_rejected)));
    s.set("resultsPopped", Json(static_cast<double>(stats.results_popped)));
    s.set("highWaterOutputItems", Json(static_cast<int64_t>(stats.high_water_output_items)));
    s.set("highWaterOutputBytes", Json(static_cast<double>(stats.high_water_output_bytes)));
    out.set("stats", s);
  }
  resolve([NSString stringWithUTF8String:out.dump().c_str()]);
}

@end
