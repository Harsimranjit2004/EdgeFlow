// W7-A04 — shared types for the React Native / Expo facade (ADR-0011, ADR-0014).

/** Status codes from the frozen EdgeFlow C ABI (ef_status.h). No new codes. */
export const EdgeFlowStatus = {
  ok: 0,
  invalidArgument: 1,
  invalidHandle: 2,
  outOfMemory: 3,
  notFound: 4,
  notSupported: 5,
  invalidState: 6,
  resourceExhausted: 7,
  cancelled: 8,
  timeout: 9,
  runtimeError: 10,
  internalError: 11,
  conflict: 12,
  pinned: 13,
  integrity: 14,
  stale: 15,
  quota: 16,
  untrusted: 17,
  archiveRejected: 18,
  busy: 19,
} as const;

export type EdgeFlowStatusCode = (typeof EdgeFlowStatus)[keyof typeof EdgeFlowStatus];

const STATUS_NAMES: Record<number, string> = {
  0: "ok",
  1: "invalid_argument",
  2: "invalid_handle",
  3: "out_of_memory",
  4: "not_found",
  5: "not_supported",
  6: "invalid_state",
  7: "resource_exhausted",
  8: "cancelled",
  9: "timeout",
  10: "runtime_error",
  11: "internal_error",
  12: "conflict",
  13: "pinned",
  14: "integrity",
  15: "stale",
  16: "quota",
  17: "untrusted",
  18: "archive_rejected",
  19: "busy",
};

/** Canonical name for a status code; mirrors ef_status_string without needing the module. */
export function statusNameFor(status: number): string {
  return STATUS_NAMES[status] ?? `status_${status}`;
}

/** Typed error: status code, status name and diagnostic message (never a native pointer). */
export class EdgeFlowError extends Error {
  readonly status: number;
  readonly statusName: string;

  constructor(status: number, statusName: string, message: string) {
    super(message);
    this.name = "EdgeFlowError";
    this.status = status;
    this.statusName = statusName;
  }
}

export function isEdgeFlowError(value: unknown): value is EdgeFlowError {
  return value instanceof EdgeFlowError;
}

/** Tensor contract from ef_predictor_input_spec / ef_predictor_output_spec. */
export interface TensorSpec {
  readonly dtype: number;
  readonly rank: number;
  readonly shape: number[];
  readonly dataSize: number;
}

export function elementCount(spec: TensorSpec): number {
  return Math.floor(spec.dataSize / Float32Array.BYTES_PER_ELEMENT);
}

export const RunState = {
  queued: 0,
  running: 1,
  completed: 2,
  failed: 3,
  cancelled: 4,
} as const;

export type RunStateValue = (typeof RunState)[keyof typeof RunState];

/** Shape exchanged with the native module over the bridge (plain JS values only). */
export interface NativeSpecPayload {
  readonly dtype: number;
  readonly rank: number;
  readonly shape: number[];
  readonly dataSize: number;
}

/** Rejection payload a native module throws: `{ code, statusName?, message? }`. */
export interface NativeErrorPayload {
  readonly code: number;
  readonly statusName?: string;
  readonly message?: string;
}

/**
 * Async-only native module contract (TurboModule spec-style).
 *
 * Every method returns a Promise: blocking native work (engine create, model
 * load, warm-up, predict, wait) is executed by the platform module on a native
 * worker, never on the JavaScript thread. Handles are opaque numeric tokens
 * kept private to the facade; no native pointer crosses into JS.
 */
export interface NativeEdgeFlowModule {
  getConstants(): { abiVersion: number; version: string };
  createEngine(maxSessions: number, storageRoot: string): Promise<number>;
  destroyEngine(engineHandle: number): Promise<void>;
  createPredictor(engineHandle: number, modelName: string): Promise<number>;
  warmPredictor(predictorHandle: number): Promise<void>;
  predictorSpec(predictorHandle: number, isInput: boolean): Promise<NativeSpecPayload>;
  predict(predictorHandle: number, input: Float32Array): Promise<Float32Array>;
  destroyPredictor(predictorHandle: number): Promise<void>;
  submit(predictorHandle: number, input: Float32Array): Promise<number>;
  pollRun(runHandle: number): Promise<number>;
  waitRun(runHandle: number, timeoutMs: number): Promise<void>;
  cancelRun(runHandle: number): Promise<void>;
  runResult(runHandle: number): Promise<Float32Array>;
  releaseRun(runHandle: number): Promise<void>;
  /** Native live-metrics snapshot; optional because host/fake modules may omit it. */
  getLiveStats?(): Promise<LiveMetrics>;
}

/** Measured native live-stream metrics from the packaged reference camera view. */
export interface LiveMetrics {
  readonly queueCapacity: number;
  readonly cameraFrames: number;
  readonly processedFrames: number;
  readonly queueDrops: number;
  readonly queueHighWater: number;
  readonly queueDepth: number;
  readonly staleResults: number;
  readonly staleThresholdMs: number;
  readonly predictErrors: number;
  readonly lastResultSeq: number;
  readonly lastCaptureTimestampMs: number;
  readonly lastAgeMs: number;
  readonly footprintMB: number;
  readonly cameraFps: number;
  readonly inferFps: number;
  readonly renderFps: number;
  readonly inferMs: number;
  readonly e2eMs: number;
  readonly inferP50Ms: number;
  readonly inferP95Ms: number;
  readonly inferP99Ms: number;
  readonly e2eP50Ms: number;
  readonly e2eP95Ms: number;
  readonly e2eP99Ms: number;
  readonly renderFrames: number;
  readonly faceDetected: boolean;
  readonly presence: number;
  readonly streamState: string;
  readonly lastError: string;
  readonly samples: number;
}

/** Bundled FaceMesh reference model metadata (no registry/trust verification is implied). */
export interface BundledFaceMeshModel {
  readonly name: string;
  readonly version: string;
  readonly source: string;
  readonly license: string;
  readonly sizeBytes: number;
  readonly sha256: string;
  readonly input: string;
  readonly output: string;
  readonly trustStatus: string;
  readonly runtime: string;
}

/** SDK info and gated capability row (M14-A01 canonical surface v2). */
export interface SdkInfo {
  readonly sdkVersion: string;
  readonly abiVersion: number;
  readonly surfaceVersion: string;
}

export interface SdkCapability {
  readonly domain: string;
  readonly milestone: string;
  readonly status: "verified" | "gated";
  readonly cAbi: "verified";
  readonly binding: "verified" | "gated";
  readonly note: string;
}
