// M7 observability over the frozen C ABI (additive v1; ABI version unchanged).
//
// Closed, bounded, privacy-allowlisted telemetry: fixed typed events only. The
// ring is process-wide and sits behind one-way hooks in the EdgeFlow session,
// scheduler and pipeline paths, so configuring telemetry here captures real
// events from M4/M5/M6 work without changing any scheduling decision. Default
// state is disabled; export is pull-based, off by default, bounded and
// rate-limited. Timestamps are JS numbers (exact to 2^53 ns ≈ 104 days of
// monotonic time; wall_clock_unix_ns is display-only and carries ms precision).
import { EdgeFlowError, EdgeFlowStatus } from "./types";
import { closedHandleError, requireRuntimeNativeModule } from "./sessions";
import type { NativeEdgeFlowRuntimeModule } from "./sessions";

export const TELEMETRY_EVENT_CODE = {
  runStart: 1,
  runEnd: 2,
  nodeStart: 3,
  nodeEnd: 4,
  admissionDecision: 5,
  taskStarted: 6,
  taskComplete: 7,
  taskCancelled: 8,
  sessionOpen: 9,
  sessionExecuted: 10,
  sessionEvicted: 11,
  sessionClosed: 12,
  sessionQuarantined: 13,
  resourcePressure: 14,
  error: 15,
  exportStatus: 16,
} as const;

export const TELEMETRY_REASON_CODE = {
  none: 0,
  deadlineExpired: 1,
  deadlineInfeasible: 2,
  estimateUnknown: 3,
  queueFull: 4,
  classCap: 5,
  oversize: 6,
  budgetExhausted: 7,
  resourceUnavailable: 8,
  cancelled: 9,
  admissionRejected: 10,
  conditionSkipped: 11,
  upstreamFailed: 12,
  allInputsSkipped: 13,
  failFast: 14,
  predicateError: 15,
  toleratedFailure: 16,
  sessionEvicted: 17,
  sessionQuarantined: 18,
  memoryPressure: 19,
  exportRejected: 20,
  schemaInvalid: 21,
  internalError: 22,
  unknown: 23,
} as const;

export const TELEMETRY_PROVENANCE = {
  unknown: 0,
  measured: 1,
  estimated: 2,
  configured: 3,
} as const;

export const TELEMETRY_BACKEND = { unknown: 0, cpu: 1, gpu: 2, npu: 3 } as const;
export const TELEMETRY_VALIDATION_CODE = {
  ok: 0,
  unsupportedSchema: 1,
  invalidField: 2,
  forbiddenPrivacy: 3,
  overBound: 4,
} as const;

export interface TelemetryConfig {
  readonly enabled?: boolean;
  readonly exportEnabled?: boolean;
  readonly capacity?: number;
  readonly exportBatchMax?: number;
  readonly exportMinIntervalNs?: number;
  readonly samplingDivisor?: number;
}

export interface TelemetryEvent {
  readonly eventCode: number;
  readonly flags?: number;
  readonly timestampMonotonicNs?: number;
  readonly wallClockUnixNs?: number;
  readonly traceId?: number;
  readonly spanId?: number;
  readonly parentSpanId?: number;
  readonly runId?: number;
  readonly nodeId?: number;
  readonly taskId?: number;
  readonly sessionId?: number;
  readonly queueWaitNs?: number;
  readonly serviceNs?: number;
  readonly durationNs?: number;
  readonly loadNs?: number;
  readonly resourceEstimateBytes?: number;
  readonly resourceProvenance?: number;
  readonly backendObserved?: number;
  readonly status?: number;
  readonly reasonCode?: number;
  readonly nodeState?: number;
  readonly runStatus?: number;
  readonly admissionOutcome?: number;
  readonly taskClass?: number;
  readonly priority?: number;
  readonly outputDtype?: string;
  readonly outputDims?: number[];
  readonly modelDigest?: string;
  readonly runtimeId?: string;
  readonly runtimeBuild?: string;
}

export interface TelemetryValidation {
  readonly valid: boolean;
  readonly status: number;
  readonly code: number;
  readonly fieldId: number;
}

export interface TelemetryQuery {
  readonly runId?: number;
  readonly traceId?: number;
  readonly eventCode?: number;
}

export interface TelemetrySnapshotInfo {
  readonly capacity: number;
  readonly stored: number;
  readonly returned: number;
  readonly totalMatched: number;
  readonly eventsSeen: number;
  readonly eventsAccepted: number;
  readonly droppedInvalid: number;
  readonly droppedOverflow: number;
  readonly droppedSampled: number;
  readonly partialEvidence: boolean;
  readonly incomplete: boolean;
}

export interface TelemetrySnapshot {
  readonly info: TelemetrySnapshotInfo;
  readonly records: TelemetryEvent[];
}

export interface LatencySummary {
  readonly sampleCount: number;
  readonly droppedSampleCount: number;
  readonly overflowCount: number;
  readonly smallSampleWarning: boolean;
  readonly provenance: number;
  readonly flags: number;
  readonly minNs: number;
  readonly maxNs: number;
  readonly totalNs: number;
  readonly bucketUpperNs: number[];
  readonly bucketCounts: number[];
  readonly p50UpperNs: number;
  readonly p95UpperNs: number;
}

export interface TelemetryReport {
  readonly schemaVersion: number;
  readonly policyVersion: number;
  readonly configVersion: number;
  readonly enabled: boolean;
  readonly exportEnabled: boolean;
  readonly flags: number;
  readonly eventCounts: number[];
  readonly recordsCapacity: number;
  readonly recordsStored: number;
  readonly eventsSeen: number;
  readonly eventsAccepted: number;
  readonly eventsDroppedInvalid: number;
  readonly eventsDroppedOverflow: number;
  readonly eventsDroppedSampled: number;
  readonly exportRejectedInvalid: number;
  readonly exportBatches: number;
  readonly exportRecords: number;
  readonly exportRateLimitedCount: number;
  readonly exportMissedRecords: number;
  readonly exportBytes: number;
  readonly runsStarted: number;
  readonly runsCompleted: number;
  readonly runsPartial: number;
  readonly runsFailed: number;
  readonly runsCancelled: number;
  readonly runsSkipped: number;
  readonly nodesStarted: number;
  readonly nodesSucceeded: number;
  readonly nodesFailed: number;
  readonly nodesCancelled: number;
  readonly nodesSkipped: number;
  readonly admissionTotal: number;
  readonly admissionAdmit: number;
  readonly admissionQueue: number;
  readonly admissionReject: number;
  readonly tasksStarted: number;
  readonly tasksCompleted: number;
  readonly tasksFailed: number;
  readonly tasksCancelled: number;
  readonly sessionOpens: number;
  readonly sessionExecutions: number;
  readonly sessionEvictions: number;
  readonly sessionClosures: number;
  readonly sessionQuarantines: number;
  readonly backendObservedUnknown: number;
  readonly backendObservedKnown: number;
  readonly lastBackendObserved: number;
  readonly memoryProvenance: number;
  readonly lastAdmissionOutcome: number;
  readonly lastAdmissionReason: number;
  readonly lastFailureReason: number;
  readonly lastReasonCode: number;
  readonly lastStatus: number;
  readonly resourceEstimateTotalBytes: number;
  readonly queueWait: LatencySummary;
  readonly serviceCold: LatencySummary;
  readonly serviceWarm: LatencySummary;
  readonly sessionLoad: LatencySummary;
  readonly pipelineLatency: LatencySummary;
}

export interface TelemetryInspector {
  readonly schemaVersion: number;
  readonly policyVersion: number;
  readonly configVersion: number;
  readonly enabled: boolean;
  readonly exportEnabled: boolean;
  readonly flags: number;
  readonly capacity: number;
  readonly stored: number;
  readonly eventsSeen: number;
  readonly eventsAccepted: number;
  readonly droppedInvalid: number;
  readonly droppedOverflow: number;
  readonly droppedSampled: number;
  readonly partialEvidence: number;
  readonly latestEventCode: number;
  readonly latestRunId: number;
  readonly latestTraceId: number;
  readonly lastAdmissionOutcome: number;
  readonly lastAdmissionReason: number;
  readonly lastFailureReason: number;
  readonly lastReasonCode: number;
  readonly lastStatus: number;
  readonly lastBackendObserved: number;
  readonly backendObservedUnknown: number;
  readonly backendObservedKnown: number;
  readonly memoryProvenance: number;
  readonly resourceEstimateTotalBytes: number;
  readonly runsCompleted: number;
  readonly runsPartial: number;
  readonly runsFailed: number;
  readonly runsCancelled: number;
  readonly runsSkipped: number;
  readonly nodesSucceeded: number;
  readonly nodesFailed: number;
  readonly nodesCancelled: number;
  readonly nodesSkipped: number;
  readonly sessionEvictions: number;
  readonly sessionQuarantines: number;
  readonly exportRecords: number;
  readonly exportRateLimitedCount: number;
  readonly exportRejectedInvalid: number;
}

export interface TelemetryRunInspection {
  readonly runId: number;
  readonly traceId: number;
  readonly runStarted: boolean;
  readonly runFinished: boolean;
  readonly incomplete: boolean;
  readonly partialEvidence: boolean;
  readonly recordCount: number;
  readonly nodeStartedCount: number;
  readonly nodeFinishedCount: number;
  readonly nodesSucceeded: number;
  readonly nodesFailed: number;
  readonly nodesCancelled: number;
  readonly nodesSkipped: number;
  readonly taskEvents: number;
  readonly sessionEvents: number;
  readonly terminalRunStatus: number;
  readonly terminalStatus: number;
  readonly reasonCode: number;
  readonly pipelineDurationNs: number;
}

export interface TelemetryExportResult {
  readonly recordsExported: number;
  readonly bytesWritten: number;
  readonly recordsSkippedInvalid: number;
  readonly rateLimited: boolean;
  readonly remainingEstimate: number;
  readonly nextSequence: number;
}

export interface TelemetryExport {
  readonly status: number;
  readonly text: string;
  readonly result: TelemetryExportResult;
}

/** Strips undefined fields and collapses JS numbers into the wire shape. */
function eventWire(event: TelemetryEvent): Record<string, unknown> {
  return {
    eventCode: event.eventCode,
    flags: event.flags ?? 0,
    timestampMonotonicNs: Math.floor(Math.min(event.timestampMonotonicNs ?? 0, Number.MAX_SAFE_INTEGER)),
    wallClockUnixNs: event.wallClockUnixNs ?? 0,
    traceId: event.traceId ?? 0,
    spanId: event.spanId ?? 0,
    parentSpanId: event.parentSpanId ?? 0,
    runId: event.runId ?? 0,
    nodeId: event.nodeId ?? 0,
    taskId: event.taskId ?? 0,
    sessionId: event.sessionId ?? 0,
    queueWaitNs: event.queueWaitNs ?? 0,
    serviceNs: event.serviceNs ?? 0,
    durationNs: event.durationNs ?? 0,
    loadNs: event.loadNs ?? 0,
    resourceEstimateBytes: event.resourceEstimateBytes ?? 0,
    resourceProvenance: event.resourceProvenance ?? 0,
    backendObserved: event.backendObserved ?? 0,
    status: event.status ?? 0,
    reasonCode: event.reasonCode ?? 0,
    nodeState: event.nodeState ?? 0,
    runStatus: event.runStatus ?? 0,
    admissionOutcome: event.admissionOutcome ?? 0,
    taskClass: event.taskClass ?? 0,
    priority: event.priority ?? 0,
    outputDtype: event.outputDtype ?? "unknown",
    outputDims: event.outputDims ?? [],
    modelDigest: event.modelDigest ?? "",
    runtimeId: event.runtimeId ?? "",
    runtimeBuild: event.runtimeBuild ?? "",
  };
}

/** Timestamp helper for hand-built events: monotonic ns is derived from `performance.now()` when available. */
export function telemetryMonotonicNowNs(): number {
  const perf = (globalThis as { performance?: { now?: () => number } }).performance;
  const ms = perf && typeof perf.now === "function" ? perf.now() : Date.now();
  return Math.floor(ms * 1_000_000);
}

/** Pure schema/privacy validation without touching a sink. */
export async function validateTelemetryEvent(
  event: TelemetryEvent,
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<TelemetryValidation> {
  const module = requireRuntimeNativeModule(native);
  return JSON.parse(await module.telemetryValidateEvent(JSON.stringify(eventWire(event)))) as TelemetryValidation;
}

/** Closeable owner of the process-wide M7 telemetry sink handle. */
export class EdgeFlowTelemetry {
  private handleValue: number | null;
  private readonly native: NativeEdgeFlowRuntimeModule;

  constructor(native: NativeEdgeFlowRuntimeModule, handle: number) {
    this.native = native;
    this.handleValue = handle;
  }

  get isClosed(): boolean {
    return this.handleValue === null;
  }

  private handle(): number {
    if (this.handleValue === null) throw closedHandleError("telemetry");
    return this.handleValue;
  }

  async emit(event: TelemetryEvent): Promise<void> {
    await this.native.telemetryEmit(this.handle(), JSON.stringify(eventWire(event)));
  }

  async snapshot(query: TelemetryQuery = {}, capacity = 64): Promise<TelemetrySnapshot> {
    return JSON.parse(
      await this.native.telemetrySnapshot(
        this.handle(),
        JSON.stringify({ runId: query.runId ?? 0, traceId: query.traceId ?? 0, eventCode: query.eventCode ?? 0 }),
        capacity,
      ),
    ) as TelemetrySnapshot;
  }

  async report(): Promise<TelemetryReport> {
    return JSON.parse(await this.native.telemetryReport(this.handle())) as TelemetryReport;
  }

  async inspect(): Promise<TelemetryInspector> {
    return JSON.parse(await this.native.telemetryInspect(this.handle())) as TelemetryInspector;
  }

  async inspectRun(runId: number): Promise<TelemetryRunInspection> {
    return JSON.parse(await this.native.telemetryInspectRun(this.handle(), runId)) as TelemetryRunInspection;
  }

  /** Pull-based bounded export: resolves with canonical closed key=value lines. */
  async exportPull(capacity = 16384): Promise<TelemetryExport> {
    return JSON.parse(await this.native.telemetryExportPull(this.handle(), capacity)) as TelemetryExport;
  }

  /** Disables hooks if this handle is active and releases the token once. */
  async close(): Promise<void> {
    const current = this.handleValue;
    if (current === null) return;
    this.handleValue = null;
    await this.native.telemetryDestroy(current);
  }
}

export async function openTelemetry(
  config: TelemetryConfig = {},
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<EdgeFlowTelemetry> {
  const module = requireRuntimeNativeModule(native);
  const payload = {
    enabled: config.enabled ?? false,
    exportEnabled: config.exportEnabled ?? false,
    capacity: config.capacity ?? 256,
    exportBatchMax: config.exportBatchMax ?? 16,
    exportMinIntervalNs: config.exportMinIntervalNs ?? 0,
    samplingDivisor: config.samplingDivisor ?? 1,
  };
  const handle = await module.telemetryConfigure(JSON.stringify(payload));
  if (handle === 0) {
    throw new EdgeFlowError(EdgeFlowStatus.internalError, "internal_error", "telemetry configure returned no handle");
  }
  return new EdgeFlowTelemetry(module, handle);
}
