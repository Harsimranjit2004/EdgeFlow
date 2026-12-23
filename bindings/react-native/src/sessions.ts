// M4 sessions & leases over the frozen C ABI (additive v1; ABI version unchanged).
//
// A session manager pools loaded runtime adapters keyed by the full pinned
// resolution identity (model, digest, runtime build, platform/config/precision/
// backend). Callers open/join a session, guard it with a lease, execute under that
// lease and release everything exactly once. Accounting numbers are EdgeFlow
// estimates, not OS/GPU memory guarantees.
import { EdgeFlowError, EdgeFlowStatus, isEdgeFlowError, statusNameFor } from "./types";
import type { EdgeFlowModelRegistry, RuntimeResolution } from "./model";

export const SESSION_STATE = {
  unloaded: 1,
  loading: 2,
  ready: 3,
  draining: 4,
  closed: 5,
  quarantined: 6,
} as const;

export interface SessionKey {
  readonly modelId: string;
  readonly version: number;
  readonly variant: string;
  readonly manifestDigest: string;
  readonly artifactSha256: string;
  readonly artifactBytes: number;
  readonly runtimeId: string;
  readonly runtimeVersion: string;
  readonly buildId: string;
  readonly devicePlatform: string;
  readonly executionConfig: string;
  readonly precision: string;
  readonly backend: string;
  readonly keyDigest: string;
}

export interface SessionInfo {
  readonly key: SessionKey;
  readonly state: number;
  readonly activeLeases: number;
  readonly maxActiveLeases: number;
  readonly consecutiveFailures: number;
  readonly loadAttempt: number;
  readonly reservedModelBytes: number;
  readonly reservedRuntimeOverheadBytes: number;
  readonly reservedWorkingSetBytes: number;
  readonly quarantineReason: string;
}

export interface SessionManagerStats {
  readonly sessionsTotal: number;
  readonly sessionsLoading: number;
  readonly sessionsReady: number;
  readonly sessionsDraining: number;
  readonly sessionsQuarantined: number;
  readonly sessionsClosed: number;
  readonly activeLeases: number;
  readonly activeExecutions: number;
  readonly maxActiveExecutionsObserved: number;
  readonly loadAttempts: number;
  readonly poolHits: number;
  readonly singleFlightJoins: number;
  readonly loadFailures: number;
  readonly pressureEvents: number;
  readonly budgetBytes: number;
  readonly accountedBytes: number;
  readonly committedBytes: number;
  readonly pendingBytes: number;
  readonly modelReservedBytes: number;
  readonly runtimeOverheadReservedBytes: number;
  readonly workingSetReservedBytes: number;
}

export interface SessionOpenOptions {
  readonly devicePlatform: string;
  readonly executionConfig: string;
  readonly precision: string;
  readonly backend: string;
}

export interface SessionManagerOptions {
  readonly registry: EdgeFlowModelRegistry;
  readonly maxSessions?: number;
  readonly maxActiveLeasesPerSession?: number;
  readonly maxConcurrentExecutions?: number;
  readonly quarantineFailureThreshold?: number;
  readonly memoryBudgetBytes: number;
  readonly safetyReserveBytes: number;
  readonly modelResidencyEstimateBytes: number;
  readonly runtimeOverheadEstimateBytes?: number;
  readonly workingSetEstimateBytes: number;
}

export interface SessionTensorSpec {
  readonly dtype: string;
  readonly rank: number;
  readonly dims: number[];
}

export interface Float32TensorInput {
  readonly dims: number[];
  readonly data: Float32Array;
  readonly dtype?: "float32";
}

export interface Float32TensorOutput {
  readonly data: Float32Array;
  readonly byteLength: number;
}

export interface NativeEdgeFlowRuntimeModule {
  sessionManagerCreate(configJson: string): Promise<number>;
  sessionManagerDestroy(handle: number): Promise<void>;
  sessionManagerShutdown(handle: number): Promise<void>;
  sessionManagerApplyMemoryPressure(handle: number, percentReduction: number): Promise<void>;
  sessionManagerGetStats(handle: number): Promise<string>;
  sessionOpen(manager: number, resolutionJson: string, optionsJson: string): Promise<number>;
  sessionRelease(session: number): Promise<void>;
  sessionGetInfo(session: number): Promise<string>;
  sessionInputSpec(session: number): Promise<string>;
  sessionOutputSpec(session: number): Promise<string>;
  sessionClose(session: number): Promise<void>;
  sessionQuarantine(session: number, reason: string): Promise<void>;
  sessionLeaseAcquire(session: number): Promise<number>;
  sessionLeaseRelease(lease: number): Promise<void>;
  sessionLeaseExecute(lease: number, inputJson: string): Promise<string>;
  sessionExecute(session: number, inputJson: string): Promise<string>;
  schedulerCreate(configJson: string): Promise<number>;
  schedulerDestroy(handle: number): Promise<void>;
  schedulerSubmit(scheduler: number, descriptorJson: string): Promise<string>;
  schedulerCancel(task: number): Promise<void>;
  schedulerTaskWait(task: number, timeoutNs: number): Promise<string>;
  schedulerTaskStatus(task: number): Promise<string>;
  schedulerTaskTakeOutput(task: number): Promise<string | null>;
  schedulerTaskRelease(task: number): Promise<void>;
  schedulerGetStats(scheduler: number): Promise<string>;
  pipelineCompile(descriptorJson: string, inputsJson: string): Promise<string>;
  pipelinePlanDigest(plan: number): Promise<string>;
  pipelinePlanDestroy(plan: number): Promise<void>;
  pipelineRun(plan: number, optionsJson: string): Promise<string>;
  telemetryConfigure(configJson: string): Promise<number>;
  telemetryDestroy(handle: number): Promise<void>;
  telemetryValidateEvent(eventJson: string): Promise<string>;
  telemetryEmit(handle: number, eventJson: string): Promise<void>;
  telemetrySnapshot(handle: number, queryJson: string, capacity: number): Promise<string>;
  telemetryReport(handle: number): Promise<string>;
  telemetryInspect(handle: number): Promise<string>;
  telemetryInspectRun(handle: number, runId: number): Promise<string>;
  telemetryExportPull(handle: number, capacity: number): Promise<string>;
  contractValidate(contractJson: string): Promise<string>;
  contractDigest(contractJson: string): Promise<string>;
  contractSerialize(contractJson: string): Promise<string>;
  contractDeserialize(text: string): Promise<string>;
  contractValidateRuntime(contractJson: string, capabilitiesJson: string): Promise<string>;
  contractValidateValues(contractJson: string, valuesJson: string, outputsMode: boolean): Promise<string>;
  operationList(): Promise<string>;
  operationDescribe(operationId: string, operationVersion: number): Promise<string>;
  operationExecute(operationId: string, operationVersion: number, inputsJson: string, outputContractJson: string | null): Promise<string>;
  predictorRegistryCreate(): Promise<string>;
  predictorRegistryDestroy(registry: number): Promise<void>;
  predictorRegistryRegisterProvider(registry: number, providerJson: string): Promise<string>;
  predictorRegistryRegisterSpec(registry: number, specJson: string): Promise<string>;
  predictorRegistryLookup(registry: number, predictorId: string, predictorVersion: number): Promise<string>;
  predictorRegistryList(registry: number): Promise<string>;
  predictorResolve(registry: number, predictorId: string, predictorVersion: number, modelRegistry: number, capabilitiesJson: string | null, verdictJson: string | null): Promise<string>;
  predictorCreateFromResolution(engineHandle: number, modelRegistry: number, resolutionJson: string): Promise<string>;
  predictorSpecSerialize(specJson: string): Promise<string>;
  predictorSpecDeserialize(text: string): Promise<string>;
  reliabilityFailureClassify(status: number, contextJson: string): Promise<string>;
  reliabilityRetryDecide(policyJson: string, failureJson: string, stateJson: string): Promise<string>;
  reliabilityEngineCreate(configJson: string): Promise<number | string>;
  reliabilityEngineDestroy(engine: number): Promise<void>;
  reliabilityEngineAllow(engine: number, scopeKey: string, nowNs: number): Promise<string>;
  reliabilityEngineRecord(engine: number, scopeKey: string, outcome: number, nowNs: number): Promise<string>;
  reliabilityEngineBreaker(engine: number, scopeKey: string, reset: boolean, nowNs: number): Promise<string>;
  reliabilityFallbackDecide(policyJson: string, candidatesJson: string, contextJson: string): Promise<string>;
  reliabilityFallbackRecovery(policyJson: string, currentSelectedIndex: number, preferredEligible: boolean, eligibleSinceNs: number, nowNs: number): Promise<string>;
  reliabilityAdaptiveEvaluate(policyJson: string, snapshotJson: string, stateJson: string): Promise<string>;
  reliabilityPublishAttempt(eventJson: string): Promise<string>;
  streamCreate(configJson: string): Promise<number | string>;
  streamDestroy(stream: number): Promise<void>;
  streamSourceCommand(stream: number, command: number, nowMonotonicNs: number): Promise<string>;
  streamSourceEvent(stream: number, event: number): Promise<string>;
  streamSourceState(stream: number): Promise<string>;
  streamPush(stream: number, pushJson: string): Promise<string>;
  streamPop(stream: number, edgeId: string, nowMonotonicNs: number): Promise<string>;
  streamPayloadView(stream: number, payloadToken: number): Promise<string>;
  streamPacketRelease(stream: number, payloadToken: number): Promise<string>;
  streamPacketSerialize(packetJson: string): Promise<string>;
  streamPacketDeserialize(text: string): Promise<string>;
  streamEdgeStats(stream: number, edgeId: string): Promise<string>;
  streamEdgeDrain(stream: number, edgeId: string): Promise<string>;
  streamProcessorCreate(configJson: string): Promise<number | string>;
  streamProcessorDestroy(processor: number): Promise<void>;
  streamProcessPoll(processor: number, nowMonotonicNs: number): Promise<string>;
  streamResultPop(processor: number): Promise<string>;
  streamProcessorStatsGet(processor: number): Promise<string>;
}

interface ReactNativeShim {
  NativeModules?: Record<string, unknown>;
}

export function mapEdgeFlowNativeError(caught: unknown): EdgeFlowError {
  if (isEdgeFlowError(caught)) return caught;
  const payload = caught as { code?: unknown; message?: unknown } | undefined;
  const status = Number(payload?.code);
  const code = Number.isFinite(status) ? status : EdgeFlowStatus.internalError;
  const name = statusNameFor(code);
  const message =
    typeof payload?.message === "string" && payload.message.length > 0 ? payload.message : name;
  return new EdgeFlowError(code, name, message);
}

export function callNative<T>(fn: () => Promise<T>): Promise<T> {
  try {
    return Promise.resolve(fn()).catch((error) => {
      throw mapEdgeFlowNativeError(error);
    });
  } catch (error) {
    return Promise.reject(mapEdgeFlowNativeError(error));
  }
}

export function wrapEdgeFlowRuntimeNative(raw: Record<string, any>): NativeEdgeFlowRuntimeModule {
  return {
    sessionManagerCreate: (config) => callNative(() => raw.sessionManagerCreate(config)),
    sessionManagerDestroy: (h) => callNative(() => raw.sessionManagerDestroy(h)),
    sessionManagerShutdown: (h) => callNative(() => raw.sessionManagerShutdown(h)),
    sessionManagerApplyMemoryPressure: (h, p) => callNative(() => raw.sessionManagerApplyMemoryPressure(h, p)),
    sessionManagerGetStats: (h) => callNative(() => raw.sessionManagerGetStats(h)),
    sessionOpen: (m, r, o) => callNative(() => raw.sessionOpen(m, r, o)),
    sessionRelease: (s) => callNative(() => raw.sessionRelease(s)),
    sessionGetInfo: (s) => callNative(() => raw.sessionGetInfo(s)),
    sessionInputSpec: (s) => callNative(() => raw.sessionInputSpec(s)),
    sessionOutputSpec: (s) => callNative(() => raw.sessionOutputSpec(s)),
    sessionClose: (s) => callNative(() => raw.sessionClose(s)),
    sessionQuarantine: (s, reason) => callNative(() => raw.sessionQuarantine(s, reason)),
    sessionLeaseAcquire: (s) => callNative(() => raw.sessionLeaseAcquire(s)),
    sessionLeaseRelease: (l) => callNative(() => raw.sessionLeaseRelease(l)),
    sessionLeaseExecute: (l, input) => callNative(() => raw.sessionLeaseExecute(l, input)),
    sessionExecute: (s, input) => callNative(() => raw.sessionExecute(s, input)),
    schedulerCreate: (config) => callNative(() => raw.schedulerCreate(config)),
    schedulerDestroy: (h) => callNative(() => raw.schedulerDestroy(h)),
    schedulerSubmit: (s, desc) => callNative(() => raw.schedulerSubmit(s, desc)),
    schedulerCancel: (t) => callNative(() => raw.schedulerCancel(t)),
    schedulerTaskWait: (t, timeoutNs) => callNative(() => raw.schedulerTaskWait(t, timeoutNs)),
    schedulerTaskStatus: (t) => callNative(() => raw.schedulerTaskStatus(t)),
    schedulerTaskTakeOutput: (t) => callNative(() => raw.schedulerTaskTakeOutput(t)),
    schedulerTaskRelease: (t) => callNative(() => raw.schedulerTaskRelease(t)),
    schedulerGetStats: (s) => callNative(() => raw.schedulerGetStats(s)),
    pipelineCompile: (descriptor, inputs) => callNative(() => raw.pipelineCompile(descriptor, inputs)),
    pipelinePlanDigest: (plan) => callNative(() => raw.pipelinePlanDigest(plan)),
    pipelinePlanDestroy: (plan) => callNative(() => raw.pipelinePlanDestroy(plan)),
    pipelineRun: (plan, options) => callNative(() => raw.pipelineRun(plan, options)),
    telemetryConfigure: (config) => callNative(() => raw.telemetryConfigure(config)),
    telemetryDestroy: (h) => callNative(() => raw.telemetryDestroy(h)),
    telemetryValidateEvent: (event) => callNative(() => raw.telemetryValidateEvent(event)),
    telemetryEmit: (h, event) => callNative(() => raw.telemetryEmit(h, event)),
    telemetrySnapshot: (h, query, capacity) => callNative(() => raw.telemetrySnapshot(h, query, capacity)),
    telemetryReport: (h) => callNative(() => raw.telemetryReport(h)),
    telemetryInspect: (h) => callNative(() => raw.telemetryInspect(h)),
    telemetryInspectRun: (h, runId) => callNative(() => raw.telemetryInspectRun(h, runId)),
    telemetryExportPull: (h, capacity) => callNative(() => raw.telemetryExportPull(h, capacity)),
    contractValidate: (contract) => callNative(() => raw.contractValidate(contract)),
    contractDigest: (contract) => callNative(() => raw.contractDigest(contract)),
    contractSerialize: (contract) => callNative(() => raw.contractSerialize(contract)),
    contractDeserialize: (text) => callNative(() => raw.contractDeserialize(text)),
    contractValidateRuntime: (contract, caps) => callNative(() => raw.contractValidateRuntime(contract, caps)),
    contractValidateValues: (contract, values, outputsMode) => callNative(() => raw.contractValidateValues(contract, values, outputsMode)),
    operationList: () => callNative(() => raw.operationList()),
    operationDescribe: (id, version) => callNative(() => raw.operationDescribe(id, version)),
    operationExecute: (id, version, inputs, outputContract) => callNative(() => raw.operationExecute(id, version, inputs, outputContract)),
    predictorRegistryCreate: () => callNative(() => raw.predictorRegistryCreate()),
    predictorRegistryDestroy: (r) => callNative(() => raw.predictorRegistryDestroy(r)),
    predictorRegistryRegisterProvider: (r, p) => callNative(() => raw.predictorRegistryRegisterProvider(r, p)),
    predictorRegistryRegisterSpec: (r, s) => callNative(() => raw.predictorRegistryRegisterSpec(r, s)),
    predictorRegistryLookup: (r, id, v) => callNative(() => raw.predictorRegistryLookup(r, id, v)),
    predictorRegistryList: (r) => callNative(() => raw.predictorRegistryList(r)),
    predictorResolve: (r, id, v, mr, caps, verdict) => callNative(() => raw.predictorResolve(r, id, v, mr, caps, verdict)),
    predictorCreateFromResolution: (engine, mr, resolution) => callNative(() => raw.predictorCreateFromResolution(engine, mr, resolution)),
    predictorSpecSerialize: (spec) => callNative(() => raw.predictorSpecSerialize(spec)),
    predictorSpecDeserialize: (text) => callNative(() => raw.predictorSpecDeserialize(text)),
    reliabilityFailureClassify: (s, c) => callNative(() => raw.reliabilityFailureClassify(s, c)),
    reliabilityRetryDecide: (p, f, s) => callNative(() => raw.reliabilityRetryDecide(p, f, s)),
    reliabilityEngineCreate: (c) => callNative(() => raw.reliabilityEngineCreate(c)),
    reliabilityEngineDestroy: (e) => callNative(() => raw.reliabilityEngineDestroy(e)),
    reliabilityEngineAllow: (e, scope, now) => callNative(() => raw.reliabilityEngineAllow(e, scope, now)),
    reliabilityEngineRecord: (e, scope, outcome, now) => callNative(() => raw.reliabilityEngineRecord(e, scope, outcome, now)),
    reliabilityEngineBreaker: (e, scope, reset, now) => callNative(() => raw.reliabilityEngineBreaker(e, scope, reset, now)),
    reliabilityFallbackDecide: (p, c, ctx) => callNative(() => raw.reliabilityFallbackDecide(p, c, ctx)),
    reliabilityFallbackRecovery: (p, idx, eligible, since, now) => callNative(() => raw.reliabilityFallbackRecovery(p, idx, eligible, since, now)),
    reliabilityAdaptiveEvaluate: (p, s, st) => callNative(() => raw.reliabilityAdaptiveEvaluate(p, s, st)),
    reliabilityPublishAttempt: (e) => callNative(() => raw.reliabilityPublishAttempt(e)),
    streamCreate: (c) => callNative(() => raw.streamCreate(c)),
    streamDestroy: (s) => callNative(() => raw.streamDestroy(s)),
    streamSourceCommand: (s, cmd, now) => callNative(() => raw.streamSourceCommand(s, cmd, now)),
    streamSourceEvent: (s, ev) => callNative(() => raw.streamSourceEvent(s, ev)),
    streamSourceState: (s) => callNative(() => raw.streamSourceState(s)),
    streamPush: (s, push) => callNative(() => raw.streamPush(s, push)),
    streamPop: (s, edge, now) => callNative(() => raw.streamPop(s, edge, now)),
    streamPayloadView: (s, token) => callNative(() => raw.streamPayloadView(s, token)),
    streamPacketRelease: (s, token) => callNative(() => raw.streamPacketRelease(s, token)),
    streamPacketSerialize: (p) => callNative(() => raw.streamPacketSerialize(p)),
    streamPacketDeserialize: (t) => callNative(() => raw.streamPacketDeserialize(t)),
    streamEdgeStats: (s, edge) => callNative(() => raw.streamEdgeStats(s, edge)),
    streamEdgeDrain: (s, edge) => callNative(() => raw.streamEdgeDrain(s, edge)),
    streamProcessorCreate: (c) => callNative(() => raw.streamProcessorCreate(c)),
    streamProcessorDestroy: (p) => callNative(() => raw.streamProcessorDestroy(p)),
    streamProcessPoll: (p, now) => callNative(() => raw.streamProcessPoll(p, now)),
    streamResultPop: (p) => callNative(() => raw.streamResultPop(p)),
    streamProcessorStatsGet: (p) => callNative(() => raw.streamProcessorStatsGet(p)),
  };
}

export function loadDefaultEdgeFlowRuntimeModule(): NativeEdgeFlowRuntimeModule | null {
  if (typeof require !== "function") return null;
  try {
    const rn = require("react-native") as ReactNativeShim;
    const legacy = rn?.NativeModules?.EdgeFlowRuntime;
    if (legacy !== null && typeof legacy === "object") {
      return wrapEdgeFlowRuntimeNative(legacy as Record<string, any>);
    }
    return null;
  } catch {
    return null;
  }
}

const MISSING_RUNTIME_MODULE =
  "EdgeFlow runtime native module (EdgeFlowRuntime) is not available. " +
  "Install a development build of @harsimranjit/edgeflow-sdk that includes the " +
  "EdgeFlowRuntime module (SDK >= 2.4.0).";

let defaultRuntimeNative: NativeEdgeFlowRuntimeModule | null | undefined;

export function getRuntimeNativeModule(): NativeEdgeFlowRuntimeModule | null {
  if (defaultRuntimeNative === undefined) defaultRuntimeNative = loadDefaultEdgeFlowRuntimeModule();
  return defaultRuntimeNative;
}

export function requireRuntimeNativeModule(explicit?: NativeEdgeFlowRuntimeModule | null): NativeEdgeFlowRuntimeModule {
  const native = explicit === undefined ? getRuntimeNativeModule() : explicit;
  if (native === null) {
    throw new EdgeFlowError(EdgeFlowStatus.notSupported, statusNameFor(EdgeFlowStatus.notSupported), MISSING_RUNTIME_MODULE);
  }
  return native;
}

export function closedHandleError(what: string): EdgeFlowError {
  return new EdgeFlowError(EdgeFlowStatus.invalidHandle, statusNameFor(EdgeFlowStatus.invalidHandle), `${what} is closed`);
}

// ---------------------------------------------------------------------------
// Base64 / Float32 tensor codec (legacy bridge has no typed-array arguments)
// ---------------------------------------------------------------------------

const B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

function bytesToBase64(bytes: Uint8Array): string {
  let out = "";
  for (let i = 0; i < bytes.length; i += 3) {
    const b0 = bytes[i];
    const b1 = i + 1 < bytes.length ? bytes[i + 1] : 0;
    const b2 = i + 2 < bytes.length ? bytes[i + 2] : 0;
    out += B64[b0 >> 2];
    out += B64[((b0 & 3) << 4) | (b1 >> 4)];
    out += i + 1 < bytes.length ? B64[((b1 & 15) << 2) | (b2 >> 6)] : "=";
    out += i + 2 < bytes.length ? B64[b2 & 63] : "=";
  }
  return out;
}

function base64ToBytes(text: string): Uint8Array {
  const clean = text.replace(/=+$/, "");
  const out = new Uint8Array(Math.floor((clean.length * 3) / 4));
  let buffer = 0;
  let bits = 0;
  let index = 0;
  for (let i = 0; i < clean.length; i += 1) {
    const value = B64.indexOf(clean[i]);
    if (value < 0) throw new Error("invalid base64 payload");
    buffer = (buffer << 6) | value;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out[index] = (buffer >> bits) & 0xff;
      index += 1;
    }
  }
  return out.subarray(0, index);
}

function float32ToBytes(data: Float32Array): Uint8Array {
  const out = new Uint8Array(data.length * 4);
  const view = new DataView(out.buffer);
  for (let i = 0; i < data.length; i += 1) view.setFloat32(i * 4, data[i], true);
  return out;
}

function bytesToFloat32(bytes: Uint8Array): Float32Array {
  const count = Math.floor(bytes.length / 4);
  const out = new Float32Array(count);
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  for (let i = 0; i < count; i += 1) out[i] = view.getFloat32(i * 4, true);
  return out;
}

export function encodeFloat32TensorWire(input: Float32TensorInput): string {
  return encodeTensorInput(input);
}

export function decodeFloat32TensorWire(resultJson: string): Float32TensorOutput {
  return decodeTensorOutput(resultJson);
}

function encodeTensorInput(input: Float32TensorInput): string {
  return JSON.stringify({
    dtype: input.dtype ?? "float32",
    dims: input.dims,
    dataBase64: bytesToBase64(float32ToBytes(input.data)),
  });
}

function decodeTensorOutput(resultJson: string): Float32TensorOutput {
  const payload = JSON.parse(resultJson) as { dataBase64?: unknown; byteLength?: unknown };
  if (typeof payload.dataBase64 !== "string") throw new Error("native session execute returned no payload");
  const bytes = base64ToBytes(payload.dataBase64);
  return {
    data: bytesToFloat32(bytes),
    byteLength: typeof payload.byteLength === "number" ? payload.byteLength : bytes.length,
  };
}

// ---------------------------------------------------------------------------
// Handle wrappers
// ---------------------------------------------------------------------------

export class EdgeFlowSessionLease {
  private handleValue: number | null;
  private readonly native: NativeEdgeFlowRuntimeModule;

  constructor(native: NativeEdgeFlowRuntimeModule, handle: number) {
    this.native = native;
    this.handleValue = handle;
  }

  get isClosed(): boolean {
    return this.handleValue === null;
  }

  private current(): number {
    if (this.handleValue === null) throw closedHandleError("session lease");
    return this.handleValue;
  }

  /** Executes one input under this lease (adapter call serialized per session). */
  async execute(input: Float32TensorInput): Promise<Float32TensorOutput> {
    const result = await this.native.sessionLeaseExecute(this.current(), encodeTensorInput(input));
    return decodeTensorOutput(result);
  }

  /** Releases the lease exactly once; repeated release is a local no-op. */
  async release(): Promise<void> {
    const current = this.handleValue;
    if (current === null) return;
    this.handleValue = null;
    await this.native.sessionLeaseRelease(current);
  }
}

/** Closeable owner of a pooled M4 session handle. */
export class EdgeFlowSession {
  private handleValue: number | null;
  private readonly native: NativeEdgeFlowRuntimeModule;

  constructor(native: NativeEdgeFlowRuntimeModule, handle: number) {
    this.native = native;
    this.handleValue = handle;
  }

  get isClosed(): boolean {
    return this.handleValue === null;
  }

  /** Opaque session token for M5 task descriptors / diagnostics. */
  get handle(): number {
    if (this.handleValue === null) throw closedHandleError("session");
    return this.handleValue;
  }

  private current(): number {
    if (this.handleValue === null) throw closedHandleError("session");
    return this.handleValue;
  }

  async info(): Promise<SessionInfo> {
    return JSON.parse(await this.native.sessionGetInfo(this.current())) as SessionInfo;
  }

  async inputSpec(): Promise<SessionTensorSpec> {
    return JSON.parse(await this.native.sessionInputSpec(this.current())) as SessionTensorSpec;
  }

  async outputSpec(): Promise<SessionTensorSpec> {
    return JSON.parse(await this.native.sessionOutputSpec(this.current())) as SessionTensorSpec;
  }

  async acquireLease(): Promise<EdgeFlowSessionLease> {
    const handle = await this.native.sessionLeaseAcquire(this.current());
    if (handle === 0) {
      throw new EdgeFlowError(EdgeFlowStatus.internalError, statusNameFor(EdgeFlowStatus.internalError), "lease acquire returned no handle");
    }
    return new EdgeFlowSessionLease(this.native, handle);
  }

  /** Convenience: internal lease acquire -> execute -> release on every path. */
  async execute(input: Float32TensorInput): Promise<Float32TensorOutput> {
    const result = await this.native.sessionExecute(this.current(), encodeTensorInput(input));
    return decodeTensorOutput(result);
  }

  /** Requests close (active leases drain first; idempotent on the core side). */
  async close(): Promise<void> {
    if (this.handleValue === null) return;
    await this.native.sessionClose(this.handleValue);
  }

  async quarantine(reason: string): Promise<void> {
    await this.native.sessionQuarantine(this.current(), reason);
  }

  /** Releases the caller's session token exactly once (does not close the pooled entry). */
  async release(): Promise<void> {
    const current = this.handleValue;
    if (current === null) return;
    this.handleValue = null;
    await this.native.sessionRelease(current);
  }
}

/** Closeable owner of one M4 session manager (pool + accounting governor). */
export class EdgeFlowSessionManager {
  private handleValue: number | null;
  private readonly native: NativeEdgeFlowRuntimeModule;

  constructor(native: NativeEdgeFlowRuntimeModule, handle: number) {
    this.native = native;
    this.handleValue = handle;
  }

  get isClosed(): boolean {
    return this.handleValue === null;
  }

  /** Opaque manager token for M5 scheduler configuration. */
  get handle(): number {
    if (this.handleValue === null) throw closedHandleError("session manager");
    return this.handleValue;
  }

  private current(): number {
    if (this.handleValue === null) throw closedHandleError("session manager");
    return this.handleValue;
  }

  async openSession(resolution: RuntimeResolution, options: SessionOpenOptions): Promise<EdgeFlowSession> {
    const handle = await this.native.sessionOpen(
      this.current(),
      JSON.stringify(resolution),
      JSON.stringify(options),
    );
    if (handle === 0) {
      throw new EdgeFlowError(EdgeFlowStatus.internalError, statusNameFor(EdgeFlowStatus.internalError), "session open returned no handle");
    }
    return new EdgeFlowSession(this.native, handle);
  }

  async stats(): Promise<SessionManagerStats> {
    return JSON.parse(await this.native.sessionManagerGetStats(this.current())) as SessionManagerStats;
  }

  async applyMemoryPressure(percentReduction: number): Promise<void> {
    await this.native.sessionManagerApplyMemoryPressure(this.current(), percentReduction);
  }

  /** Closes every session and rejects new opens; EF_BUSY until sessions drain. */
  async shutdown(): Promise<void> {
    await this.native.sessionManagerShutdown(this.current());
  }

  /** Destroys the manager handle exactly once. */
  async close(): Promise<void> {
    const current = this.handleValue;
    if (current === null) return;
    this.handleValue = null;
    await this.native.sessionManagerDestroy(current);
  }
}

export async function openSessionManager(
  options: SessionManagerOptions,
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<EdgeFlowSessionManager> {
  const module = requireRuntimeNativeModule(native);
  const payload = {
    registry: options.registry.handle,
    maxSessions: options.maxSessions ?? 4,
    maxActiveLeasesPerSession: options.maxActiveLeasesPerSession ?? 2,
    maxConcurrentExecutions: options.maxConcurrentExecutions ?? 1,
    quarantineFailureThreshold: options.quarantineFailureThreshold ?? 3,
    memoryBudgetBytes: options.memoryBudgetBytes,
    safetyReserveBytes: options.safetyReserveBytes,
    modelResidencyEstimateBytes: options.modelResidencyEstimateBytes,
    runtimeOverheadEstimateBytes: options.runtimeOverheadEstimateBytes ?? 0,
    workingSetEstimateBytes: options.workingSetEstimateBytes,
  };
  const handle = await module.sessionManagerCreate(JSON.stringify(payload));
  if (handle === 0) {
    throw new EdgeFlowError(EdgeFlowStatus.internalError, statusNameFor(EdgeFlowStatus.internalError), "session manager create returned no handle");
  }
  return new EdgeFlowSessionManager(module, handle);
}