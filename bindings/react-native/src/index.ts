// W7-A04 — React Native / Expo facade over the approved EdgeFlow C ABI
// (ADR-0011, ADR-0014).
//
// Thin transport: opaque handles are numeric tokens owned by closeable wrapper
// objects; inputs are copied for the call; outputs are copied into new
// Float32Array copies; every blocking operation is a Promise executed on a
// native worker (never on the JS thread); there is no scheduler or policy in
// the facade — callers choose how to dispatch and observe promises.
import { loadDefaultNativeModule } from "./native";
import { getModelNativeModule } from "./model";
import type { EdgeFlowModelRegistry, RuntimeResolution } from "./model";
import {
  EdgeFlowError,
  EdgeFlowStatus,
  RunState,
  elementCount,
  isEdgeFlowError,
  statusNameFor,
} from "./types";
import type {
  BundledFaceMeshModel,
  LiveMetrics,
  NativeEdgeFlowModule,
  NativeErrorPayload,
  RunStateValue,
  SdkCapability,
  SdkInfo,
  TensorSpec,
} from "./types";

export { EdgeFlowError, EdgeFlowStatus, RunState, statusNameFor } from "./types";
export {
  EdgeFlowModelRegistry,
  EdgeFlowTrustStore,
  MODEL_STATE,
  MODEL_VERDICT,
  TRUST_VERDICT,
  finalizeRuntimeCapabilities,
  getModelNativeModule,
  isRuntimeCapabilitiesStale,
  loadDefaultEdgeFlowModelModule,
  modelManifestDigest,
  openModelRegistry,
  openTrustStore,
  probeRuntimeCapabilities,
  serializeRuntimeCapabilities,
  signedManifestPayload,
  verifyEd25519,
  verifyFileIntegrity,
  wrapEdgeFlowModelNative,
} from "./model";
export {
  EdgeFlowSession,
  EdgeFlowSessionLease,
  EdgeFlowSessionManager,
  SESSION_STATE,
  getRuntimeNativeModule,
  loadDefaultEdgeFlowRuntimeModule,
  openSessionManager,
  wrapEdgeFlowRuntimeNative,
} from "./sessions";
export type {
  Float32TensorInput,
  Float32TensorOutput,
  NativeEdgeFlowRuntimeModule,
  SessionInfo,
  SessionKey,
  SessionManagerOptions,
  SessionManagerStats,
  SessionOpenOptions,
  SessionTensorSpec,
} from "./sessions";
export {
  EdgeFlowScheduler,
  EdgeFlowSchedulerTask,
  SCHEDULER_OUTCOME,
  SCHEDULER_REASON,
  TASK_CLASS,
  TASK_POLICY_MODE,
  TASK_STATE,
  openScheduler,
} from "./scheduler";
export type {
  SchedulerConfig,
  SchedulerDecision,
  SchedulerOptions,
  SchedulerStats,
  TaskStatus,
  TaskSubmitDescriptor,
  TaskSubmitResult,
  WaitResult,
} from "./scheduler";
export {
  EdgeFlowPipelinePlan,
  PIPELINE_AGGREGATION_POLICY,
  PIPELINE_CONDITION,
  PIPELINE_DIAGNOSTIC_CODE,
  PIPELINE_EDGE_KIND,
  PIPELINE_FAILURE_POLICY,
  PIPELINE_NODE_KIND,
  PIPELINE_NODE_STATE,
  PIPELINE_RUN_STATUS,
  compilePipeline,
} from "./pipeline";
export type {
  PipelineCompileInputs,
  PipelineCompileResult,
  PipelineDescriptor,
  PipelineDiagnostic,
  PipelineEdge,
  PipelineGraphOutput,
  PipelineModelFact,
  PipelineNode,
  PipelineNodeStatus,
  PipelinePort,
  PipelineRunInputBinding,
  PipelineRunOptions,
  PipelineRunResult,
  PipelineRunSessionBinding,
} from "./pipeline";
export {
  EdgeFlowTelemetry,
  TELEMETRY_BACKEND,
  TELEMETRY_EVENT_CODE,
  TELEMETRY_PROVENANCE,
  TELEMETRY_REASON_CODE,
  TELEMETRY_VALIDATION_CODE,
  openTelemetry,
  telemetryMonotonicNowNs,
  validateTelemetryEvent,
} from "./telemetry";
export type {
  LatencySummary,
  TelemetryConfig,
  TelemetryEvent,
  TelemetryExport,
  TelemetryExportResult,
  TelemetryInspector,
  TelemetryQuery,
  TelemetryReport,
  TelemetryRunInspection,
  TelemetrySnapshot,
  TelemetrySnapshotInfo,
  TelemetryValidation,
} from "./telemetry";
export {
  EdgeFlowPredictorRegistry,
  CONTRACT_LAYER,
  contractDeserialize,
  contractDigest,
  contractSerialize,
  contractValidate,
  contractValidateRuntime,
  contractValidateValues,
  openPredictorRegistry,
  operationDescribe,
  operationExecute,
  operationList,
  predictorSpecDeserialize,
  predictorSpecSerialize,
} from "./contract";
export type {
  BoundValueInput,
  Contract,
  ContractDeserializeResult,
  ContractDigestResult,
  ContractError,
  ContractSerializeResult,
  ContractStatusResult,
  ContractTensor,
  ContractValidation,
  InputProviderInfo,
  OperationDescription,
  OperationDescribeResult,
  OperationExecuteResult,
  OperationInfo,
  OperationOutput,
  PredictorCreateResult,
  PredictorInfo,
  PredictorOpRef,
  PredictorResolution,
  PredictorResolveResult,
  PredictorSpec,
  PredictorSpecStatusResult,
  PredictorSpecTextResult,
} from "./contract";
export {
  EdgeFlowReliabilityEngine,
  ADAPTIVE_ACTION,
  ADAPTIVE_REASON,
  BREAKER_OUTCOME,
  BREAKER_STATE,
  FAILURE_CLASS,
  FALLBACK_STEP_KIND,
  FALLBACK_TRIGGER,
  IDEMPOTENCY,
  OPERATION_BOUNDARY,
  RETRY_ACTION,
  RETRY_REASON,
  classifyFailure,
  decideFallback,
  decideFallbackRecovery,
  decideRetry,
  evaluateAdaptive,
  openReliabilityEngine,
  publishAttempt,
} from "./reliability";
export type {
  AdaptiveDecision,
  AdaptiveDecisionResult,
  AdaptivePolicy,
  AdaptiveSignal,
  AdaptiveSnapshot,
  AdaptiveState,
  AttemptEvent,
  BreakerDecision,
  BreakerDecisionResult,
  BreakerInfo,
  BreakerInfoResult,
  BreakerRecord,
  BreakerRecordResult,
  FailureClassifyResult,
  FailureContext,
  FailureInfo,
  FallbackCandidate,
  FallbackContext,
  FallbackDecision,
  FallbackDecisionResult,
  FallbackPolicy,
  FallbackRecoveryDecision,
  FallbackRecoveryResult,
  ReliabilityEngineConfig,
  ReliabilityError,
  ReliabilityStatusResult,
  RetryDecision,
  RetryDecisionResult,
  RetryPolicy,
  RetryState,
} from "./reliability";
export {
  EdgeFlowStream,
  EdgeFlowStreamProcessor,
  STREAM_PACKET_FLAG,
  STREAM_POLICY,
  STREAM_SOURCE_COMMAND,
  STREAM_SOURCE_EVENT,
  STREAM_SOURCE_STATE,
  STREAM_TOPOLOGY,
  createStreamProcessor,
  openStream,
  streamPacketDeserialize,
  streamPacketSerialize,
} from "./stream";
export type {
  StreamConfig,
  StreamEdgeConfig,
  StreamError,
  StreamPacket,
  StreamPacketDeserializeMessage,
  StreamPacketMessage,
  StreamPacketTextMessage,
  StreamPayloadMessage,
  StreamProcessOutcome,
  StreamProcessOutcomeMessage,
  StreamProcessorOptions,
  StreamProcessorStats,
  StreamProcessorStatsMessage,
  StreamPushInput,
  StreamResult,
  StreamResultMessage,
  StreamSourceResult,
  StreamSourceResultMessage,
  StreamSourceState,
  StreamSourceStateMessage,
  StreamStats,
  StreamStatsMessage,
} from "./stream";
export type {
  CapabilitySnapshot,
  CompatibilityResult,
  DiscoverCompatibleResult,
  IntegrityResult,
  LeaseAcquisition,
  ModelArtifactSpec,
  ModelCacheStats,
  ModelConstraints,
  ModelManifest,
  ModelRecord,
  NativeEdgeFlowModelModule,
  OpenModelRegistryOptions,
  OpenTrustStoreOptions,
  ReconcileReport,
  ResolveModelQuery,
  RuntimeCapabilities,
  RuntimeResolution,
  SignedImportOptions,
  SignedImportResult,
  SignedManifest,
  SignedManifestSignature,
  TensorContract,
  TrustKey,
  TrustState,
  TrustVerdictReport,
} from "./model";
export type {
  BundledFaceMeshModel,
  EdgeFlowStatusCode,
  LiveMetrics,
  NativeEdgeFlowModule,
  NativeErrorPayload,
  RunStateValue,
  SdkCapability,
  SdkInfo,
  TensorSpec,
} from "./types";

export const SDK_VERSION = "2.5.1";
export const SURFACE_VERSION = "edgeflow.sdk.surface.v2";
export const ABI_VERSION = 1;
export const DEFAULT_TIMEOUT_MS = 30_000;

/** Native component name exported by the package's Expo config plugin (iOS reference view). */
export const LIVE_REFERENCE_CAMERA_COMPONENT = "EdgeFlowCameraView";
/** ARKit face-anchored 3D lens view (USDZ assets, e.g. aviator.usdz); iOS TrueDepth devices only. */
export const AR_LENS_COMPONENT = "EdgeFlowARLensView";
export const LIVE_FILTER_STYLES = ["none", "glasses", "hat", "paint", "neon"] as const;
export type LiveFilterStyle = (typeof LIVE_FILTER_STYLES)[number];

/**
 * Bundled FaceMesh reference model shipped with the package's iOS reference
 * module. It is staged from the app bundle into the engine storage root; it is
 * NOT signed/verified through the M1/M2 registry/trust APIs.
 */
export const BUNDLED_FACEMESH_MODEL: BundledFaceMeshModel = {
  name: "facemesh",
  version: "1.0.0",
  source: "@harsimranjit/edgeflow-sdk native/ios/assets/facemesh.pte (bundled resource)",
  license: "Apache-2.0 (FACEMESH_LICENSE.txt)",
  sizeBytes: 2_470_068,
  sha256: "01a62af25f9038801edf65e5433348b83d0f40359e4c800114d9fa70e3b2ee8a",
  input: "[1,3,192,192] float32 RGB [0,1], channels-first; Apple Vision face-box square crop",
  output: "[1,1405] float32 = 468 landmarks x 3 coordinates + 1 presence score",
  trustStatus: "bundled reference artifact; not M1/M2 registry-verified",
  runtime: "ExecuTorch 1.5.0 portable kernels (float32); EdgeFlow C ABI v1",
};

/** Canonical capability matrix (M14-A01); only M0 is exposed in facade v2. */
export const CAPABILITY_REPORT: readonly SdkCapability[] = [
  { domain: "core", milestone: "M0", status: "verified", cAbi: "verified", binding: "verified", note: "Curated engine/predictor/run/buffer workflow; iOS native reference module + bundled FaceMesh camera view." },
  { domain: "models", milestone: "M1", status: "verified", cAbi: "verified", binding: "verified", note: "Model registry/register/import/activate/lease/rollback/remove/cache/reconcile/compatibility bound via EdgeFlowModel. Delegated transfer callbacks remain unbound." },
  { domain: "trust", milestone: "M2", status: "verified", cAbi: "verified", binding: "verified", note: "Pinned roots, signed-manifest verification, durable freshness state, integrity verify and signed import bound via EdgeFlowModel." },
  { domain: "runtime", milestone: "M3", status: "verified", cAbi: "verified", binding: "verified", note: "Runtime probe/finalize/serialize/staleness, pinned resolution and resolved predictor creation bound via EdgeFlowModel." },
  { domain: "sessions", milestone: "M4", status: "verified", cAbi: "verified", binding: "verified", note: "Keyed session pool, leases, quotas/pressure, quarantine and execute bound via EdgeFlowRuntime; host arm64 estimates only." },
  { domain: "scheduler", milestone: "M5", status: "verified", cAbi: "verified", binding: "verified", note: "Single global scheduler, admission outcomes/reasons, task wait/status/cancel/take-output/release and stats bound via EdgeFlowRuntime; native in-flight cancel unsupported." },
  { domain: "pipeline", milestone: "M6", status: "verified", cAbi: "verified", binding: "verified", note: "Bounded typed DAG compile with pinned model facts + diagnostics/cycle witness, immutable plan digest, synchronous caller-thread run over the M5 scheduler and output/node statuses bound via EdgeFlowRuntime." },
  { domain: "telemetry", milestone: "M7", status: "verified", cAbi: "verified", binding: "verified", note: "Closed typed event validate/emit, bounded ring snapshot, metrics report with histogram percentile bounds, inspector, run inspection and pull export bound via EdgeFlowRuntime; live app metrics remain the reference view liveMetrics() snapshot." },
  { domain: "contracts_predictor", milestone: "M8", status: "verified", cAbi: "verified", binding: "verified", note: "Contract validate/digest/serialize/deserialize/runtime+values validation, allowlisted operations list/describe/execute and named predictor registry resolve/factory handoff bound via EdgeFlowRuntime; provider implementations remain out of scope." },
  { domain: "reliability", milestone: "M9", status: "verified", cAbi: "verified", binding: "verified", note: "Failure taxonomy, bounded retries, scoped circuit breakers, approved fallback ladder + recovery dwell, pure adaptive proposals and privacy-safe attempt publication bound via EdgeFlowRuntime; device thermal/pressure signals Unverified (app-declared fixtures)." },
  { domain: "streaming", milestone: "M10", status: "verified", cAbi: "verified", binding: "verified", note: "Modality-neutral bounded stream rings (latest-only/preserve/block), packet clock/GAP/EOS/deadline metadata, source lifecycle, payload tokens, poll-based processor driving M6 plans via M5 bound via EdgeFlowRuntime; live camera view keeps its own internal latest-frame queue." },
];

const MISSING_MODULE_MESSAGE =
  "EdgeFlow native module is not available. EdgeFlow requires a custom React Native / Expo " +
  "development build with the EdgeFlow native module; Expo Go cannot load arbitrary custom " +
  "native modules. Expected TurboModule or NativeModule named 'EdgeFlow'.";

function localError(status: number, message: string): EdgeFlowError {
  return new EdgeFlowError(status, statusNameFor(status), message);
}

function closedError(what: string): EdgeFlowError {
  return localError(EdgeFlowStatus.invalidHandle, `${what} is closed`);
}

function unavailableError(message: string): EdgeFlowError {
  return localError(EdgeFlowStatus.notSupported, message);
}

/** Maps a native rejection payload `{ code, statusName?, message? }` to EdgeFlowError. */
function mapNativeError(caught: unknown): EdgeFlowError {
  if (isEdgeFlowError(caught)) return caught;
  const payload = caught as NativeErrorPayload | undefined;
  const status =
    typeof payload?.code === "number" ? payload.code : EdgeFlowStatus.internalError;
  const statusName =
    typeof payload?.statusName === "string" && payload.statusName.length > 0
      ? payload.statusName
      : statusNameFor(status);
  const message =
    typeof payload?.message === "string" && payload.message.length > 0
      ? payload.message
      : statusName;
  return new EdgeFlowError(status, statusName, message);
}

export interface EdgeFlowEngineOptions {
  readonly maxSessions: number;
  readonly storageRoot: string;
}

export interface EdgeFlowFacade {
  readonly abiVersion: number;
  readonly version: string;
  readonly loadError: string | null;
  readonly available: boolean;
  readonly sdkInfo: SdkInfo;
  readonly sdkVersion: string;
  capabilityReport(): readonly SdkCapability[];
  liveMetrics(): Promise<LiveMetrics>;
  createEngine(options: EdgeFlowEngineOptions): Promise<EdgeFlowEngine>;
}

/**
 * Creates a facade bound to a native module. Tests pass a fake module; apps can
 * pass theirs explicitly or omit the argument to resolve the default module.
 */
export function createEdgeFlow(nativeModule?: NativeEdgeFlowModule | null): EdgeFlowFacade {
  const resolved = nativeModule === undefined ? loadDefaultNativeModule() : nativeModule;
  return new DefaultEdgeFlowFacade(resolved);
}

class DefaultEdgeFlowFacade implements EdgeFlowFacade {
  private readonly native: NativeEdgeFlowModule | null;

  constructor(native: NativeEdgeFlowModule | null) {
    this.native = native;
  }

  get loadError(): string | null {
    return this.native === null ? MISSING_MODULE_MESSAGE : null;
  }

  get available(): boolean {
    return this.native !== null;
  }

  get sdkInfo(): SdkInfo {
    return { sdkVersion: SDK_VERSION, abiVersion: ABI_VERSION, surfaceVersion: SURFACE_VERSION };
  }

  get sdkVersion(): string {
    return SDK_VERSION;
  }

  capabilityReport(): readonly SdkCapability[] {
    return CAPABILITY_REPORT.map((row) => ({ ...row }));
  }

  get abiVersion(): number {
    if (this.native === null) throw unavailableError(MISSING_MODULE_MESSAGE);
    return this.native.getConstants().abiVersion;
  }

  get version(): string {
    if (this.native === null) throw unavailableError(MISSING_MODULE_MESSAGE);
    return this.native.getConstants().version;
  }

  async liveMetrics(): Promise<LiveMetrics> {
    if (this.native === null) throw unavailableError(MISSING_MODULE_MESSAGE);
    if (typeof this.native.getLiveStats !== "function") {
      throw unavailableError("live metrics are not available from this native module");
    }
    try {
      return await this.native.getLiveStats();
    } catch (caught) {
      throw mapNativeError(caught);
    }
  }

  async createEngine(options: EdgeFlowEngineOptions): Promise<EdgeFlowEngine> {
    if (this.native === null) throw unavailableError(MISSING_MODULE_MESSAGE);
    const native = this.native;
    try {
      const handle = await native.createEngine(options.maxSessions, options.storageRoot);
      if (handle === 0) {
        throw localError(EdgeFlowStatus.internalError, "native engine create returned no handle");
      }
      return new EdgeFlowEngine(native, handle);
    } catch (caught) {
      throw mapNativeError(caught);
    }
  }
}

/** Closeable owner of one opaque engine handle. */
export class EdgeFlowEngine {
  private readonly native: NativeEdgeFlowModule;
  private handle: number | null;

  constructor(native: NativeEdgeFlowModule, handle: number) {
    this.native = native;
    this.handle = handle;
  }

  get isClosed(): boolean {
    return this.handle === null;
  }

  async createPredictor(modelName: string): Promise<EdgeFlowPredictor> {
    const current = this.handle;
    if (current === null) throw closedError("engine");
    try {
      const handle = await this.native.createPredictor(current, modelName);
      if (handle === 0) {
        throw localError(
          EdgeFlowStatus.internalError,
          "native predictor create returned no handle",
        );
      }
      return new EdgeFlowPredictor(this.native, handle);
    } catch (caught) {
      throw mapNativeError(caught);
    }
  }

  /**
   * Creates a predictor bound to an exact M3 pinned resolution (ef_runtime_predictor_create):
   * re-verifies the M1 record, digest, artifact blob, runtime snapshot freshness and tensor
   * contract through the registered runtime adapter, then returns an ordinary predictor handle.
   */
  async createResolvedPredictor(
    registry: EdgeFlowModelRegistry,
    resolution: RuntimeResolution,
  ): Promise<EdgeFlowPredictor> {
    const current = this.handle;
    if (current === null) throw closedError("engine");
    const modelNative = getModelNativeModule();
    if (modelNative === null) {
      throw unavailableError(
        "EdgeFlow model/runtime native module (EdgeFlowModel) is not available in this build",
      );
    }
    try {
      const handle = await modelNative.runtimePredictorCreate(
        current,
        registry.handle,
        JSON.stringify(resolution),
      );
      if (handle === 0) {
        throw localError(EdgeFlowStatus.internalError, "native resolved predictor create returned no handle");
      }
      return new EdgeFlowPredictor(this.native, handle);
    } catch (caught) {
      throw mapNativeError(caught);
    }
  }

  /** Releases the native engine handle exactly once; repeated closes are local no-ops. */
  async close(): Promise<void> {
    const current = this.handle;
    if (current === null) return;
    this.handle = null;
    await this.native.destroyEngine(current);
  }
}

/** Closeable owner of one opaque predictor handle. */
export class EdgeFlowPredictor {
  private readonly native: NativeEdgeFlowModule;
  private handle: number | null;

  constructor(native: NativeEdgeFlowModule, handle: number) {
    this.native = native;
    this.handle = handle;
  }

  get isClosed(): boolean {
    return this.handle === null;
  }

  private currentHandle(): number {
    if (this.handle === null) throw closedError("predictor");
    return this.handle;
  }

  async inputSpec(): Promise<TensorSpec> {
    return this.spec(true);
  }

  async outputSpec(): Promise<TensorSpec> {
    return this.spec(false);
  }

  private async spec(isInput: boolean): Promise<TensorSpec> {
    const current = this.currentHandle();
    try {
      const payload = await this.native.predictorSpec(current, isInput);
      return {
        dtype: payload.dtype,
        rank: payload.rank,
        shape: [...payload.shape],
        dataSize: payload.dataSize,
      };
    } catch (caught) {
      throw mapNativeError(caught);
    }
  }

  async warm(): Promise<void> {
    const current = this.currentHandle();
    try {
      await this.native.warmPredictor(current);
    } catch (caught) {
      throw mapNativeError(caught);
    }
  }

  /** Runs prediction on the native worker and resolves with a copied Float32Array. */
  async predict(input: Float32Array): Promise<Float32Array> {
    const current = this.currentHandle();
    try {
      const output = await this.native.predict(current, input);
      return new Float32Array(output);
    } catch (caught) {
      throw mapNativeError(caught);
    }
  }

  async submit(input: Float32Array): Promise<EdgeFlowRun> {
    const current = this.currentHandle();
    const spec = await this.outputSpec();
    const expected = elementCount(spec);
    try {
      const runHandle = await this.native.submit(current, input);
      if (runHandle === 0) {
        throw localError(EdgeFlowStatus.internalError, "native submit returned no run handle");
      }
      return new EdgeFlowRun(this.native, runHandle, expected);
    } catch (caught) {
      throw mapNativeError(caught);
    }
  }

  /** submit -> wait -> result -> release, all awaited; the run is always released. */
  async predictViaRun(
    input: Float32Array,
    timeoutMs: number = DEFAULT_TIMEOUT_MS,
  ): Promise<Float32Array> {
    const run = await this.submit(input);
    try {
      await run.wait(timeoutMs);
      return await run.result();
    } finally {
      await run.close();
    }
  }

  /** Releases the native predictor handle exactly once; repeated closes are local no-ops. */
  async close(): Promise<void> {
    const current = this.handle;
    if (current === null) return;
    this.handle = null;
    await this.native.destroyPredictor(current);
  }
}

/** Closeable owner of one opaque run handle returned by ef_predictor_submit. */
export class EdgeFlowRun {
  private readonly native: NativeEdgeFlowModule;
  private handle: number | null;
  private readonly outputElements: number;

  constructor(native: NativeEdgeFlowModule, handle: number, outputElements: number) {
    this.native = native;
    this.handle = handle;
    this.outputElements = outputElements;
  }

  get isClosed(): boolean {
    return this.handle === null;
  }

  private currentHandle(): number {
    if (this.handle === null) throw closedError("run");
    return this.handle;
  }

  async poll(): Promise<RunStateValue> {
    const current = this.currentHandle();
    try {
      return (await this.native.pollRun(current)) as RunStateValue;
    } catch (caught) {
      throw mapNativeError(caught);
    }
  }

  async wait(timeoutMs: number): Promise<void> {
    const current = this.currentHandle();
    try {
      await this.native.waitRun(current, timeoutMs);
    } catch (caught) {
      throw mapNativeError(caught);
    }
  }

  async cancel(): Promise<void> {
    const current = this.currentHandle();
    try {
      await this.native.cancelRun(current);
    } catch (caught) {
      throw mapNativeError(caught);
    }
  }

  async result(): Promise<Float32Array> {
    const current = this.currentHandle();
    try {
      const output = await this.native.runResult(current);
      const copy = new Float32Array(output);
      if (copy.length !== this.outputElements) {
        throw localError(
          EdgeFlowStatus.runtimeError,
          `output length ${copy.length} does not match expected ${this.outputElements}`,
        );
      }
      return copy;
    } catch (caught) {
      throw mapNativeError(caught);
    }
  }

  /** Releases the native run handle exactly once; output buffers stay valid. */
  async close(): Promise<void> {
    const current = this.handle;
    if (current === null) return;
    this.handle = null;
    await this.native.releaseRun(current);
  }
}