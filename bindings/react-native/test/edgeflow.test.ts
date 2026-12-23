// W7-A04 — host tests for the React Native / Expo facade (ADR-0011, ADR-0014).
//
// A scripted NativeEdgeFlowModule exercises wrapper lifecycle, error mapping
// and async behaviour without react-native or a device. The same contract cases
// run in Kotlin (EdgeFlowFacadeTest) and Swift (EdgeFlowFacadeTests).
import test from "node:test";
import assert from "node:assert/strict";
import {
  DEFAULT_TIMEOUT_MS,
  EdgeFlowError,
  ABI_VERSION,
  CAPABILITY_REPORT,
  SDK_VERSION,
  SURFACE_VERSION,
  EdgeFlowStatus,
  RunState,
  createEdgeFlow,
  statusNameFor,
} from "../src/index";
import type {
  NativeEdgeFlowModule,
  NativeSpecPayload,
} from "../src/types";

class FakeNativeModule implements NativeEdgeFlowModule {
  abiVersion = 1;
  version = "0.1.0-dev";
  lastError = "";
  engineStatus = 0;
  predictorStatus = 0;
  warmStatus = 0;
  specStatus = 0;
  predictStatus = 0;
  submitStatus = 0;
  pollStatus = 0;
  pollState: number = RunState.running;
  waitStatus = 0;
  cancelStatus = 0;
  resultStatus = 0;
  prediction = 3.75;
  inputSpecPayload: NativeSpecPayload = {
    dtype: 1,
    rank: 1,
    shape: [2, 0, 0, 0, 0, 0, 0, 0],
    dataSize: 8,
  };
  outputSpecPayload: NativeSpecPayload = {
    dtype: 1,
    rank: 1,
    shape: [1, 0, 0, 0, 0, 0, 0, 0],
    dataSize: 4,
  };

  engineCalls = 0;
  predictorCalls = 0;
  predictCalls = 0;
  submitCalls = 0;
  resultCalls = 0;
  destroyedEngines: number[] = [];
  destroyedPredictors: number[] = [];
  releasedRuns: number[] = [];
  predictStarted?: () => void;

  private rejectIf(status: number): void {
    if (status !== 0) {
      throw {
        code: status,
        statusName: statusNameFor(status),
        message: this.lastError,
      };
    }
  }

  getConstants(): { abiVersion: number; version: string } {
    return { abiVersion: this.abiVersion, version: this.version };
  }

  async createEngine(_maxSessions: number, _storageRoot: string): Promise<number> {
    this.engineCalls += 1;
    this.rejectIf(this.engineStatus);
    return 0x100;
  }

  async destroyEngine(engineHandle: number): Promise<void> {
    this.destroyedEngines.push(engineHandle);
  }

  async createPredictor(engineHandle: number, _modelName: string): Promise<number> {
    void engineHandle;
    this.predictorCalls += 1;
    this.rejectIf(this.predictorStatus);
    return 0x200;
  }

  async warmPredictor(_predictorHandle: number): Promise<void> {
    this.rejectIf(this.warmStatus);
  }

  async predictorSpec(_predictorHandle: number, isInput: boolean): Promise<NativeSpecPayload> {
    this.rejectIf(this.specStatus);
    return isInput ? this.inputSpecPayload : this.outputSpecPayload;
  }

  async predict(_predictorHandle: number, _input: Float32Array): Promise<Float32Array> {
    this.predictCalls += 1;
    this.predictStarted?.();
    this.rejectIf(this.predictStatus);
    return new Float32Array([this.prediction]);
  }

  async destroyPredictor(predictorHandle: number): Promise<void> {
    this.destroyedPredictors.push(predictorHandle);
  }

  async submit(_predictorHandle: number, _input: Float32Array): Promise<number> {
    this.submitCalls += 1;
    this.rejectIf(this.submitStatus);
    return 0x300;
  }

  async pollRun(_runHandle: number): Promise<number> {
    this.rejectIf(this.pollStatus);
    return this.pollState;
  }

  async waitRun(_runHandle: number, _timeoutMs: number): Promise<void> {
    this.rejectIf(this.waitStatus);
  }

  async cancelRun(_runHandle: number): Promise<void> {
    this.rejectIf(this.cancelStatus);
  }

  async runResult(_runHandle: number): Promise<Float32Array> {
    this.resultCalls += 1;
    this.rejectIf(this.resultStatus);
    return new Float32Array([this.prediction]);
  }

  async releaseRun(runHandle: number): Promise<void> {
    this.releasedRuns.push(runHandle);
  }
}

async function expectRejection(promise: Promise<unknown>): Promise<EdgeFlowError> {
  try {
    await promise;
  } catch (error) {
    assert.ok(error instanceof EdgeFlowError, `expected EdgeFlowError, got ${String(error)}`);
    return error as EdgeFlowError;
  }
  assert.fail("expected promise to reject");
}

async function makeEngine(fake: FakeNativeModule) {
  const facade = createEdgeFlow(fake);
  const engine = await facade.createEngine({ maxSessions: 4, storageRoot: "test-root" });
  return { facade, engine };
}

async function makePredictor(fake: FakeNativeModule) {
  const { engine } = await makeEngine(fake);
  const predictor = await engine.createPredictor("mock");
  return predictor;
}

test("missing native module reports loadError and rejects before any native call", async () => {
  const facade = createEdgeFlow(null);
  assert.equal(facade.available, false);
  assert.ok(facade.loadError?.includes("development build"));
  assert.ok(facade.loadError?.includes("Expo Go"));
  const error = await expectRejection(
    facade.createEngine({ maxSessions: 4, storageRoot: "x" }),
  );
  assert.equal(error.status, EdgeFlowStatus.notSupported);
  assert.equal(error.statusName, "not_supported");
  assert.ok(error.message.includes("EdgeFlow native module is not available"));
});

test("engine close is idempotent and releases once", async () => {
  const fake = new FakeNativeModule();
  const { engine } = await makeEngine(fake);
  assert.deepEqual(fake.destroyedEngines, []);
  await engine.close();
  await engine.close();
  assert.equal(engine.isClosed, true);
  assert.deepEqual(fake.destroyedEngines, [0x100]);
});

test("closed engine rejects locally without calling native", async () => {
  const fake = new FakeNativeModule();
  const { engine } = await makeEngine(fake);
  await engine.close();
  const error = await expectRejection(engine.createPredictor("mock"));
  assert.equal(error.status, EdgeFlowStatus.invalidHandle);
  assert.equal(error.message, "engine is closed");
  assert.equal(fake.predictorCalls, 0);
});

test("engine create rejection maps code, statusName and message", async () => {
  const fake = new FakeNativeModule();
  fake.engineStatus = EdgeFlowStatus.invalidArgument;
  fake.lastError = "max_sessions must be greater than zero";
  const facade = createEdgeFlow(fake);
  const error = await expectRejection(
    facade.createEngine({ maxSessions: 0, storageRoot: "x" }),
  );
  assert.equal(error.status, EdgeFlowStatus.invalidArgument);
  assert.equal(error.statusName, "invalid_argument");
  assert.equal(error.message, "max_sessions must be greater than zero");
  assert.equal(fake.engineCalls, 1);
});

test("createPredictor rejection delivers not_found with native message", async () => {
  const fake = new FakeNativeModule();
  const { engine } = await makeEngine(fake);
  fake.predictorStatus = EdgeFlowStatus.notFound;
  fake.lastError = "no executor registered under that name";
  const error = await expectRejection(engine.createPredictor("missing"));
  assert.equal(error.status, EdgeFlowStatus.notFound);
  assert.equal(error.statusName, "not_found");
  assert.equal(error.message, "no executor registered under that name");
});

test("predictor spec is parsed into plain values", async () => {
  const fake = new FakeNativeModule();
  const predictor = await makePredictor(fake);
  const spec = await predictor.inputSpec();
  assert.equal(spec.dtype, 1);
  assert.equal(spec.rank, 1);
  assert.deepEqual(spec.shape, [2, 0, 0, 0, 0, 0, 0, 0]);
  assert.equal(spec.dataSize, 8);
  const output = await predictor.outputSpec();
  assert.equal(output.dataSize, 4);
});

test("predictor spec rejection maps status and message", async () => {
  const fake = new FakeNativeModule();
  const predictor = await makePredictor(fake);
  fake.specStatus = EdgeFlowStatus.invalidHandle;
  fake.lastError = "stale predictor handle";
  const error = await expectRejection(predictor.outputSpec());
  assert.equal(error.status, EdgeFlowStatus.invalidHandle);
  assert.equal(error.message, "stale predictor handle");
});

test("predict resolves with a copied Float32Array output", async () => {
  const fake = new FakeNativeModule();
  const predictor = await makePredictor(fake);
  const output = await predictor.predict(new Float32Array([1.5, 2.25]));
  assert.equal(output.length, 1);
  assert.equal(output[0], 3.75);
  assert.equal(fake.predictCalls, 1);
});

test("predict rejection maps status code and message", async () => {
  const fake = new FakeNativeModule();
  const predictor = await makePredictor(fake);
  fake.predictStatus = EdgeFlowStatus.runtimeError;
  fake.lastError = "executor returned no output";
  const error = await expectRejection(predictor.predict(new Float32Array([0, 0])));
  assert.equal(error.status, EdgeFlowStatus.runtimeError);
  assert.equal(error.statusName, "runtime_error");
  assert.equal(error.message, "executor returned no output");
});

test("closed predictor rejects locally without calling native", async () => {
  const fake = new FakeNativeModule();
  const predictor = await makePredictor(fake);
  await predictor.close();
  await predictor.close();
  const error = await expectRejection(predictor.predict(new Float32Array([0, 0])));
  assert.equal(error.status, EdgeFlowStatus.invalidHandle);
  assert.equal(error.message, "predictor is closed");
  assert.equal(fake.predictCalls, 0);
  assert.deepEqual(fake.destroyedPredictors, [0x200]);
});

test("warm maps success and rejection", async () => {
  const fake = new FakeNativeModule();
  const predictor = await makePredictor(fake);
  await predictor.warm();
  fake.warmStatus = EdgeFlowStatus.invalidState;
  fake.lastError = "predictor is not loaded";
  const error = await expectRejection(predictor.warm());
  assert.equal(error.status, EdgeFlowStatus.invalidState);
  assert.equal(error.message, "predictor is not loaded");
});

test("submit, wait, result and close release the run exactly once", async () => {
  const fake = new FakeNativeModule();
  const predictor = await makePredictor(fake);
  const run = await predictor.submit(new Float32Array([1.5, 2.25]));
  await run.wait(1000);
  const result = await run.result();
  assert.equal(result.length, 1);
  assert.equal(result[0], 3.75);
  assert.equal(fake.resultCalls, 1);
  await run.close();
  await run.close();
  assert.deepEqual(fake.releasedRuns, [0x300]);
  const error = await expectRejection(run.result());
  assert.equal(error.message, "run is closed");
  assert.equal(fake.resultCalls, 1);
});

test("run poll states and cancel map cleanly", async () => {
  const fake = new FakeNativeModule();
  const predictor = await makePredictor(fake);
  const run = await predictor.submit(new Float32Array([0, 0]));
  fake.pollState = RunState.queued;
  assert.equal(await run.poll(), RunState.queued);
  await run.cancel();
  fake.pollState = RunState.cancelled;
  assert.equal(await run.poll(), RunState.cancelled);
  await run.close();
});

test("run wait timeout is a rejection, not a state", async () => {
  const fake = new FakeNativeModule();
  const predictor = await makePredictor(fake);
  fake.waitStatus = EdgeFlowStatus.timeout;
  fake.lastError = "wait timed out";
  const run = await predictor.submit(new Float32Array([0, 0]));
  const error = await expectRejection(run.wait(0));
  assert.equal(error.status, EdgeFlowStatus.timeout);
  assert.equal(error.message, "wait timed out");
  await run.close();
});

test("predictViaRun uses submit, wait, result and releases the run", async () => {
  const fake = new FakeNativeModule();
  const predictor = await makePredictor(fake);
  const output = await predictor.predictViaRun(new Float32Array([1.5, 2.25]), 500);
  assert.equal(output[0], 3.75);
  assert.equal(fake.submitCalls, 1);
  assert.equal(fake.resultCalls, 1);
  assert.deepEqual(fake.releasedRuns, [0x300]);
  assert.equal(DEFAULT_TIMEOUT_MS, 30_000);
});

test("predict is asynchronous and does not block the JS thread", async () => {
  const fake = new FakeNativeModule();
  const predictor = await makePredictor(fake);
  let started = 0;
  fake.predictStarted = () => {
    started += 1;
  };
  const pending = predictor.predict(new Float32Array([1.5, 2.25]));
  // Synchronous code after the call runs before the promise resolves.
  let synchronousWork = 0;
  for (let i = 0; i < 1000; i += 1) synchronousWork += 1;
  assert.equal(synchronousWork, 1000);
  const output = await pending;
  assert.equal(started, 1);
  assert.equal(output[0], 3.75);
});

test("M14 SDK info and capability report expose only gated surface truth", () => {
  const facade = createEdgeFlow(new FakeNativeModule());
  assert.equal(SDK_VERSION, "2.5.0");
  assert.equal(SURFACE_VERSION, "edgeflow.sdk.surface.v2");
  assert.equal(ABI_VERSION, 1);
  assert.equal(facade.sdkVersion, "2.5.0");
  assert.deepEqual(facade.sdkInfo, {
    sdkVersion: "2.5.0",
    abiVersion: 1,
    surfaceVersion: "edgeflow.sdk.surface.v2",
  });
  const report = facade.capabilityReport();
  assert.equal(report.length, 11);
  assert.equal(CAPABILITY_REPORT.length, 11);
  assert.deepEqual(report.map((row) => row.milestone), [
    "M0", "M1", "M2", "M3", "M4", "M5", "M6", "M7", "M8", "M9", "M10",
  ]);
  assert.equal(report[0].status, "verified");
  for (const row of report.slice(1, 9)) {
    // M1-M8 (models, trust, runtime, sessions, scheduler, pipeline, telemetry, contracts) are bound through the native modules.
    assert.equal(row.status, "verified");
    assert.equal(row.cAbi, "verified");
    assert.equal(row.binding, "verified");
    assert.doesNotMatch(row.note, /deferred/);
  }
  for (const row of report.slice(9)) {
    assert.equal(row.status, "verified");
    assert.equal(row.cAbi, "verified");
    assert.equal(row.binding, "verified");
  }
});

test("M14 additive status codes map names and errors without empty success", async () => {
  const expected: Array<[number, string]> = [
    [12, "conflict"], [13, "pinned"], [14, "integrity"], [15, "stale"],
    [16, "quota"], [17, "untrusted"], [18, "archive_rejected"], [19, "busy"],
  ];
  for (const [code, name] of expected) {
    assert.equal(statusNameFor(code), name);
  }
  const fake = new FakeNativeModule();
  const facade = createEdgeFlow(fake);
  fake.engineStatus = EdgeFlowStatus.untrusted;
  fake.lastError = "signed manifest trust rejected";
  const error = await expectRejection(facade.createEngine({ maxSessions: 1, storageRoot: "x" }));
  assert.equal(error.status, 17);
  assert.equal(error.statusName, "untrusted");
  assert.equal(error.message, "signed manifest trust rejected");
});

test("M14 capability report keeps M0-M10 rows accurate (all verified in 2.5.0)", () => {
  const facade = createEdgeFlow(new FakeNativeModule());
  const gated = facade.capabilityReport().filter((row) => row.status === "gated");
  assert.equal(gated.length, 0);
  const verified = facade.capabilityReport().filter((row) => row.status === "verified");
  assert.equal(verified.length, 11);
  for (const row of verified) {
    assert.equal(row.cAbi, "verified");
    assert.equal(row.binding, "verified");
    assert.doesNotMatch(row.note, /deferred/);
  }
});

test("v2.1 iOS reference package metadata and liveMetrics contract are exported", async () => {
  const { BUNDLED_FACEMESH_MODEL, LIVE_REFERENCE_CAMERA_COMPONENT } = await import("../src/index.js");
  assert.equal(LIVE_REFERENCE_CAMERA_COMPONENT, "EdgeFlowCameraView");
  assert.equal(BUNDLED_FACEMESH_MODEL.name, "facemesh");
  assert.equal(BUNDLED_FACEMESH_MODEL.sizeBytes, 2470068);
  assert.equal(BUNDLED_FACEMESH_MODEL.sha256, "01a62af25f9038801edf65e5433348b83d0f40359e4c800114d9fa70e3b2ee8a");
  assert.ok(BUNDLED_FACEMESH_MODEL.trustStatus.includes("not M1/M2"));
  const fake = new FakeNativeModule();
  (fake as any).getLiveStats = async () => ({ queueCapacity: 1, cameraFrames: 1, processedFrames: 1, queueDrops: 0, queueHighWater: 1, queueDepth: 0, staleResults: 0, staleThresholdMs: 150, predictErrors: 0, lastResultSeq: 1, lastCaptureTimestampMs: 1, lastAgeMs: 1, footprintMB: 1, cameraFps: 1, inferFps: 1, renderFps: 1, inferMs: 1, e2eMs: 1, inferP50Ms: 1, inferP95Ms: 1, inferP99Ms: 1, e2eP50Ms: 1, e2eP95Ms: 1, e2eP99Ms: 1, renderFrames: 1, faceDetected: true, presence: 1, streamState: "camera_active", lastError: "", samples: 1 });
  const facade = createEdgeFlow(fake);
  const metrics = await facade.liveMetrics();
  assert.equal(metrics.streamState, "camera_active");
  assert.equal(metrics.queueHighWater, 1);
});
