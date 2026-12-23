// Host tests for the M7 telemetry facade (EdgeFlowRuntime native module).
import test from "node:test";
import assert from "node:assert/strict";
import {
  EdgeFlowError,
  EdgeFlowStatus,
  TELEMETRY_EVENT_CODE,
  TELEMETRY_PROVENANCE,
  openTelemetry,
  telemetryMonotonicNowNs,
  validateTelemetryEvent,
  wrapEdgeFlowRuntimeNative,
} from "../src/index";
import type { NativeEdgeFlowRuntimeModule, TelemetryEvent, TelemetryReport } from "../src/index";

const REPORT: TelemetryReport = {
  schemaVersion: 1,
  policyVersion: 1,
  configVersion: 1,
  enabled: true,
  exportEnabled: true,
  flags: 0,
  eventCounts: new Array(16).fill(0),
  recordsCapacity: 256,
  recordsStored: 3,
  eventsSeen: 3,
  eventsAccepted: 3,
  eventsDroppedInvalid: 0,
  eventsDroppedOverflow: 0,
  eventsDroppedSampled: 0,
  exportRejectedInvalid: 0,
  exportBatches: 1,
  exportRecords: 3,
  exportRateLimitedCount: 0,
  exportMissedRecords: 0,
  exportBytes: 120,
  runsStarted: 1,
  runsCompleted: 1,
  runsPartial: 0,
  runsFailed: 0,
  runsCancelled: 0,
  runsSkipped: 0,
  nodesStarted: 1,
  nodesSucceeded: 1,
  nodesFailed: 0,
  nodesCancelled: 0,
  nodesSkipped: 0,
  admissionTotal: 1,
  admissionAdmit: 1,
  admissionQueue: 0,
  admissionReject: 0,
  tasksStarted: 1,
  tasksCompleted: 1,
  tasksFailed: 0,
  tasksCancelled: 0,
  sessionOpens: 1,
  sessionExecutions: 1,
  sessionEvictions: 0,
  sessionClosures: 0,
  sessionQuarantines: 0,
  backendObservedUnknown: 1,
  backendObservedKnown: 0,
  lastBackendObserved: 0,
  memoryProvenance: 2,
  lastAdmissionOutcome: 2,
  lastAdmissionReason: 0,
  lastFailureReason: 0,
  lastReasonCode: 0,
  lastStatus: 0,
  resourceEstimateTotalBytes: 2470068,
  queueWait: { sampleCount: 1, droppedSampleCount: 0, overflowCount: 0, smallSampleWarning: true, provenance: 1, flags: 0, minNs: 100, maxNs: 100, totalNs: 100, bucketUpperNs: new Array(12).fill(0), bucketCounts: new Array(12).fill(0), p50UpperNs: 0, p95UpperNs: 0 },
  serviceCold: { sampleCount: 1, droppedSampleCount: 0, overflowCount: 0, smallSampleWarning: true, provenance: 1, flags: 0, minNs: 5000, maxNs: 5000, totalNs: 5000, bucketUpperNs: new Array(12).fill(0), bucketCounts: new Array(12).fill(0), p50UpperNs: 0, p95UpperNs: 0 },
  serviceWarm: { sampleCount: 0, droppedSampleCount: 0, overflowCount: 0, smallSampleWarning: true, provenance: 1, flags: 1, minNs: 0, maxNs: 0, totalNs: 0, bucketUpperNs: new Array(12).fill(0), bucketCounts: new Array(12).fill(0), p50UpperNs: 0, p95UpperNs: 0 },
  sessionLoad: { sampleCount: 0, droppedSampleCount: 0, overflowCount: 0, smallSampleWarning: true, provenance: 1, flags: 1, minNs: 0, maxNs: 0, totalNs: 0, bucketUpperNs: new Array(12).fill(0), bucketCounts: new Array(12).fill(0), p50UpperNs: 0, p95UpperNs: 0 },
  pipelineLatency: { sampleCount: 1, droppedSampleCount: 0, overflowCount: 0, smallSampleWarning: true, provenance: 1, flags: 0, minNs: 8000, maxNs: 8000, totalNs: 8000, bucketUpperNs: new Array(12).fill(0), bucketCounts: new Array(12).fill(0), p50UpperNs: 0, p95UpperNs: 0 },
};

function makeFake() {
  const calls: Array<{ method: string; args: unknown[] }> = [];
  const destroyed: number[] = [];
  let rejectWith: { code: number; message: string } | null = null;
  const record = (method: string, args: unknown[]) => {
    calls.push({ method, args });
    if (rejectWith) {
      const failure = rejectWith;
      rejectWith = null;
      throw failure;
    }
  };
  const raw = {
    telemetryConfigure: async (configJson: string) => {
      record("telemetryConfigure", [configJson]);
      return 901;
    },
    telemetryDestroy: async (handle: number) => {
      record("telemetryDestroy", [handle]);
      destroyed.push(handle);
    },
    telemetryValidateEvent: async (eventJson: string) => {
      record("telemetryValidateEvent", [eventJson]);
      const parsed = JSON.parse(eventJson) as { modelDigest?: string };
      const forbidden = typeof parsed.modelDigest === "string" && parsed.modelDigest.includes("/");
      return JSON.stringify({
        valid: !forbidden,
        status: forbidden ? EdgeFlowStatus.invalidArgument : 0,
        code: forbidden ? 3 : 0,
        fieldId: forbidden ? 12 : 0,
      });
    },
    telemetryEmit: async (handle: number, eventJson: string) => {
      record("telemetryEmit", [handle, eventJson]);
    },
    telemetrySnapshot: async (handle: number, queryJson: string, capacity: number) => {
      record("telemetrySnapshot", [handle, queryJson, capacity]);
      return JSON.stringify({
        info: { capacity: 256, stored: 1, returned: 1, totalMatched: 1, eventsSeen: 1, eventsAccepted: 1, droppedInvalid: 0, droppedOverflow: 0, droppedSampled: 0, partialEvidence: false, incomplete: true },
        records: [{ eventCode: 1, flags: 0, runId: 77, timestampMonotonicNs: 123456789 }],
      });
    },
    telemetryReport: async (handle: number) => {
      record("telemetryReport", [handle]);
      return JSON.stringify(REPORT);
    },
    telemetryInspect: async (handle: number) => {
      record("telemetryInspect", [handle]);
      return JSON.stringify({ enabled: true, exportEnabled: true, capacity: 256, stored: 3, eventsSeen: 3, eventsAccepted: 3, partialEvidence: 0, latestRunId: 77 });
    },
    telemetryInspectRun: async (handle: number, runId: number) => {
      record("telemetryInspectRun", [handle, runId]);
      return JSON.stringify({ runId, traceId: 5, runStarted: true, runFinished: true, incomplete: false, partialEvidence: false, recordCount: 4, terminalRunStatus: 1, pipelineDurationNs: 8000 });
    },
    telemetryExportPull: async (handle: number, capacity: number) => {
      record("telemetryExportPull", [handle, capacity]);
      return JSON.stringify({
        status: 0,
        text: "event=1 run_id=77\n",
        result: { recordsExported: 1, bytesWritten: 18, recordsSkippedInvalid: 0, rateLimited: false, remainingEstimate: 0, nextSequence: 2 },
      });
    },
  };
  return {
    native: raw as unknown as NativeEdgeFlowRuntimeModule,
    raw: raw as unknown as Record<string, any>,
    calls,
    destroyed,
    setReject: (value: { code: number; message: string } | null) => {
      rejectWith = value;
    },
  };
}

test("M7 telemetry: configure, emit, snapshot, report, inspect, run inspection and export", async () => {
  const f = makeFake();
  const telemetry = await openTelemetry({ enabled: true, exportEnabled: true, capacity: 256, exportBatchMax: 8 }, f.native);
  const config = JSON.parse(f.calls[0].args[0] as string) as Record<string, unknown>;
  assert.equal(config.enabled, true);
  assert.equal(config.exportEnabled, true);
  assert.equal(config.capacity, 256);
  assert.equal(config.exportBatchMax, 8);
  assert.equal(config.samplingDivisor, 1);

  const event: TelemetryEvent = {
    eventCode: TELEMETRY_EVENT_CODE.error,
    runId: 77,
    resourceProvenance: TELEMETRY_PROVENANCE.estimated,
    resourceEstimateBytes: 2470068,
    modelDigest: "1a7c".repeat(16),
    traceId: 0,
  };
  await telemetry.emit(event);
  const emitCall = f.calls.find((c) => c.method === "telemetryEmit")!;
  assert.equal(emitCall.args[0], 901);
  const wire = JSON.parse(emitCall.args[1] as string) as Record<string, unknown>;
  assert.equal(wire.eventCode, 15);
  assert.equal(wire.outputDtype, "unknown");
  assert.equal(wire.runtimeId, "");
  assert.deepEqual(wire.outputDims, []);

  const snapshot = await telemetry.snapshot({ runId: 77 }, 16);
  assert.equal(snapshot.info.stored, 1);
  assert.equal(snapshot.records[0].runId, 77);
  const snapCall = f.calls.find((c) => c.method === "telemetrySnapshot")!;
  assert.deepEqual(JSON.parse(snapCall.args[1] as string), { runId: 77, traceId: 0, eventCode: 0 });
  assert.equal(snapCall.args[2], 16);

  const report = await telemetry.report();
  assert.equal(report.runsCompleted, 1);
  assert.equal(report.serviceCold.minNs, 5000);
  assert.equal(report.serviceCold.smallSampleWarning, true);
  assert.equal(report.eventCounts.length, 16);

  const inspector = (await telemetry.inspect()) as unknown as { latestRunId: number };
  assert.equal(inspector.latestRunId, 77);

  const inspection = await telemetry.inspectRun(77);
  assert.equal(inspection.runStarted, true);
  assert.equal(inspection.pipelineDurationNs, 8000);

  const exported = await telemetry.exportPull();
  assert.match(exported.text, /run_id=77/);
  assert.equal(exported.result.recordsExported, 1);
  assert.equal(f.calls.find((c) => c.method === "telemetryExportPull")!.args[1], 16384);

  await telemetry.close();
  await telemetry.close();
  assert.deepEqual(f.destroyed, [901]);
  await assert.rejects(
    () => telemetry.report(),
    (error: unknown) => error instanceof EdgeFlowError && error.status === EdgeFlowStatus.invalidHandle,
  );
});

test("M7 validation is pure and reports privacy rejection with status", async () => {
  const f = makeFake();
  assert.equal((await validateTelemetryEvent({ eventCode: 1 }, f.native)).valid, true);
  const rejected = await validateTelemetryEvent({ eventCode: 1, modelDigest: "/private/path" }, f.native);
  assert.equal(rejected.valid, false);
  assert.equal(rejected.code, 3);
  assert.equal(rejected.fieldId, 12);
  assert.equal(rejected.status, EdgeFlowStatus.invalidArgument);
});

test("M7 errors map through the wrapper and timestamps stay within safe integer range", async () => {
  const f = makeFake();
  const native = wrapEdgeFlowRuntimeNative(f.raw);
  const telemetry = await openTelemetry({ enabled: true }, native);
  f.setReject({ code: 1, message: "event validation failed: forbidden privacy field" });
  await assert.rejects(
    () => telemetry.emit({ eventCode: 1 }),
    (error: unknown) =>
      error instanceof EdgeFlowError &&
      error.status === 1 &&
      error.statusName === "invalid_argument" &&
      error.message === "event validation failed: forbidden privacy field",
  );
  const now = telemetryMonotonicNowNs();
  assert.ok(now > 0 && now <= Number.MAX_SAFE_INTEGER);
  await telemetry.close();
});
