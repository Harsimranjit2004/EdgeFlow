// Host tests for the M4 sessions & leases facade (EdgeFlowRuntime native module).
import test from "node:test";
import assert from "node:assert/strict";
import {
  EdgeFlowError,
  EdgeFlowStatus,
  SESSION_STATE,
  openSessionManager,
  wrapEdgeFlowRuntimeNative,
} from "../src/index";
import type {
  EdgeFlowModelRegistry,
  NativeEdgeFlowRuntimeModule,
  RuntimeResolution,
  SessionInfo,
  SessionManagerStats,
} from "../src/index";

const RESOLUTION: RuntimeResolution = {
  modelId: "org.edgeflow.facemesh",
  version: 1,
  variant: "fp32",
  manifestDigest: "1a7cfb4b10b455c026b31876a0e39b5599d0345f2953504b47a8ddf9cc01889e",
  artifactSha256: "01a62af25f9038801edf65e5433348b83d0f40359e4c800114d9fa70e3b2ee8a",
  artifactBytes: 2470068,
  runtimeId: "executorch",
  runtimeVersion: "1.5.0",
  buildId: "test",
  snapshotKey: "4fd20e82d3428a03".repeat(4),
  state: 5,
  verdict: 2,
  reasons: 0,
  detail: "",
};

const INFO: SessionInfo = {
  key: {
    modelId: "org.edgeflow.facemesh",
    version: 1,
    variant: "fp32",
    manifestDigest: RESOLUTION.manifestDigest,
    artifactSha256: RESOLUTION.artifactSha256,
    artifactBytes: RESOLUTION.artifactBytes,
    runtimeId: "executorch",
    runtimeVersion: "1.5.0",
    buildId: "test",
    devicePlatform: "ios-arm64",
    executionConfig: "sync-default",
    precision: "fp32",
    backend: "cpu",
    keyDigest: "ab".repeat(32),
  },
  state: SESSION_STATE.ready,
  activeLeases: 0,
  maxActiveLeases: 2,
  consecutiveFailures: 0,
  loadAttempt: 1,
  reservedModelBytes: 2470068,
  reservedRuntimeOverheadBytes: 0,
  reservedWorkingSetBytes: 262144,
  quarantineReason: "",
};

const STATS: SessionManagerStats = {
  sessionsTotal: 1,
  sessionsLoading: 0,
  sessionsReady: 1,
  sessionsDraining: 0,
  sessionsQuarantined: 0,
  sessionsClosed: 0,
  activeLeases: 0,
  activeExecutions: 0,
  maxActiveExecutionsObserved: 0,
  loadAttempts: 1,
  poolHits: 0,
  singleFlightJoins: 0,
  loadFailures: 0,
  pressureEvents: 0,
  budgetBytes: 64 * 1024 * 1024,
  accountedBytes: 2470068 + 262144,
  committedBytes: 2470068 + 262144,
  pendingBytes: 0,
  modelReservedBytes: 2470068,
  runtimeOverheadReservedBytes: 0,
  workingSetReservedBytes: 262144,
};

class FakeRuntimeNative {
  calls: Array<{ method: string; args: unknown[] }> = [];
  rejectWith: { code: number; message: string } | null = null;
  destroyedManagers: number[] = [];
  releasedSessions: number[] = [];
  releasedLeases: number[] = [];
  closedSessions: number[] = [];

  private record(method: string, args: unknown[]): void {
    this.calls.push({ method, args });
    if (this.rejectWith) {
      const failure = this.rejectWith;
      this.rejectWith = null;
      throw failure;
    }
  }

  async sessionManagerCreate(configJson: string): Promise<number> {
    this.record("sessionManagerCreate", [configJson]);
    return 301;
  }
  async sessionManagerDestroy(handle: number): Promise<void> {
    this.record("sessionManagerDestroy", [handle]);
    this.destroyedManagers.push(handle);
  }
  async sessionManagerShutdown(handle: number): Promise<void> {
    this.record("sessionManagerShutdown", [handle]);
  }
  async sessionManagerApplyMemoryPressure(handle: number, percentReduction: number): Promise<void> {
    this.record("sessionManagerApplyMemoryPressure", [handle, percentReduction]);
  }
  async sessionManagerGetStats(handle: number): Promise<string> {
    this.record("sessionManagerGetStats", [handle]);
    return JSON.stringify(STATS);
  }
  async sessionOpen(manager: number, resolutionJson: string, optionsJson: string): Promise<number> {
    this.record("sessionOpen", [manager, resolutionJson, optionsJson]);
    return 401;
  }
  async sessionRelease(session: number): Promise<void> {
    this.record("sessionRelease", [session]);
    this.releasedSessions.push(session);
  }
  async sessionGetInfo(session: number): Promise<string> {
    this.record("sessionGetInfo", [session]);
    return JSON.stringify(INFO);
  }
  async sessionInputSpec(session: number): Promise<string> {
    this.record("sessionInputSpec", [session]);
    return JSON.stringify({ dtype: "float32", rank: 4, dims: [1, 3, 192, 192] });
  }
  async sessionOutputSpec(session: number): Promise<string> {
    this.record("sessionOutputSpec", [session]);
    return JSON.stringify({ dtype: "float32", rank: 2, dims: [1, 1405] });
  }
  async sessionClose(session: number): Promise<void> {
    this.record("sessionClose", [session]);
    this.closedSessions.push(session);
  }
  async sessionQuarantine(session: number, reason: string): Promise<void> {
    this.record("sessionQuarantine", [session, reason]);
  }
  async sessionLeaseAcquire(session: number): Promise<number> {
    this.record("sessionLeaseAcquire", [session]);
    return 501;
  }
  async sessionLeaseRelease(lease: number): Promise<void> {
    this.record("sessionLeaseRelease", [lease]);
    this.releasedLeases.push(lease);
  }
  async schedulerCreate(_configJson: string): Promise<number> {
    throw new Error("M5 not exercised in M4 tests");
  }
  async schedulerDestroy(_handle: number): Promise<void> {
    throw new Error("M5 not exercised in M4 tests");
  }
  async schedulerSubmit(_scheduler: number, _descriptorJson: string): Promise<string> {
    throw new Error("M5 not exercised in M4 tests");
  }
  async schedulerCancel(_task: number): Promise<void> {
    throw new Error("M5 not exercised in M4 tests");
  }
  async schedulerTaskWait(_task: number, _timeoutNs: number): Promise<string> {
    throw new Error("M5 not exercised in M4 tests");
  }
  async schedulerTaskStatus(_task: number): Promise<string> {
    throw new Error("M5 not exercised in M4 tests");
  }
  async schedulerTaskTakeOutput(_task: number): Promise<string | null> {
    throw new Error("M5 not exercised in M4 tests");
  }
  async schedulerTaskRelease(_task: number): Promise<void> {
    throw new Error("M5 not exercised in M4 tests");
  }
  async schedulerGetStats(_scheduler: number): Promise<string> {
    throw new Error("M5 not exercised in M4 tests");
  }

  async pipelineCompile(_descriptorJson: string, _inputsJson: string): Promise<string> {
    throw new Error("M6 not exercised in M4 tests");
  }
  async pipelinePlanDigest(_plan: number): Promise<string> {
    throw new Error("M6 not exercised in M4 tests");
  }
  async pipelinePlanDestroy(_plan: number): Promise<void> {
    throw new Error("M6 not exercised in M4 tests");
  }
  async pipelineRun(_plan: number, _optionsJson: string): Promise<string> {
    throw new Error("M6 not exercised in M4 tests");
  }

  async telemetryConfigure(_configJson: string): Promise<number> {
    throw new Error("M7 not exercised in M4 tests");
  }
  async telemetryDestroy(_handle: number): Promise<void> {
    throw new Error("M7 not exercised in M4 tests");
  }
  async telemetryValidateEvent(_eventJson: string): Promise<string> {
    throw new Error("M7 not exercised in M4 tests");
  }
  async telemetryEmit(_handle: number, _eventJson: string): Promise<void> {
    throw new Error("M7 not exercised in M4 tests");
  }
  async telemetrySnapshot(_handle: number, _queryJson: string, _capacity: number): Promise<string> {
    throw new Error("M7 not exercised in M4 tests");
  }
  async telemetryReport(_handle: number): Promise<string> {
    throw new Error("M7 not exercised in M4 tests");
  }
  async telemetryInspect(_handle: number): Promise<string> {
    throw new Error("M7 not exercised in M4 tests");
  }
  async telemetryInspectRun(_handle: number, _runId: number): Promise<string> {
    throw new Error("M7 not exercised in M4 tests");
  }
  async telemetryExportPull(_handle: number, _capacity: number): Promise<string> {
    throw new Error("M7 not exercised in M4 tests");
  }

  async contractValidate(_json: string): Promise<string> {
    throw new Error("M8 not exercised in M4 tests");
  }
  async contractDigest(_json: string): Promise<string> {
    throw new Error("M8 not exercised in M4 tests");
  }
  async contractSerialize(_json: string): Promise<string> {
    throw new Error("M8 not exercised in M4 tests");
  }
  async contractDeserialize(_json: string): Promise<string> {
    throw new Error("M8 not exercised in M4 tests");
  }
  async contractValidateRuntime(_contractJson: string, _capabilitiesJson: string): Promise<string> {
    throw new Error("M8 not exercised in M4 tests");
  }
  async contractValidateValues(_contractJson: string, _valuesJson: string, _outputsMode: boolean): Promise<string> {
    throw new Error("M8 not exercised in M4 tests");
  }
  async operationList(): Promise<string> {
    throw new Error("M8 not exercised in M4 tests");
  }
  async operationDescribe(_id: string, _version: number): Promise<string> {
    throw new Error("M8 not exercised in M4 tests");
  }
  async operationExecute(_id: string, _version: number, _inputsJson: string, _outputContractJson: string | null): Promise<string> {
    throw new Error("M8 not exercised in M4 tests");
  }
  async predictorRegistryCreate(): Promise<string> {
    throw new Error("M8 not exercised in M4 tests");
  }
  async predictorRegistryDestroy(_registry: number): Promise<void> {
    throw new Error("M8 not exercised in M4 tests");
  }
  async predictorRegistryRegisterProvider(_registry: number, _providerJson: string): Promise<string> {
    throw new Error("M8 not exercised in M4 tests");
  }
  async predictorRegistryRegisterSpec(_registry: number, _specJson: string): Promise<string> {
    throw new Error("M8 not exercised in M4 tests");
  }
  async predictorRegistryLookup(_registry: number, _predictorId: string, _predictorVersion: number): Promise<string> {
    throw new Error("M8 not exercised in M4 tests");
  }
  async predictorRegistryList(_registry: number): Promise<string> {
    throw new Error("M8 not exercised in M4 tests");
  }
  async predictorResolve(_registry: number, _predictorId: string, _predictorVersion: number, _modelRegistry: number, _capabilitiesJson: string | null, _verdictJson: string | null): Promise<string> {
    throw new Error("M8 not exercised in M4 tests");
  }
  async predictorCreateFromResolution(_engineHandle: number, _modelRegistry: number, _resolutionJson: string): Promise<string> {
    throw new Error("M8 not exercised in M4 tests");
  }
  async predictorSpecSerialize(_specJson: string): Promise<string> {
    throw new Error("M8 not exercised in M4 tests");
  }
  async predictorSpecDeserialize(_text: string): Promise<string> {
    throw new Error("M8 not exercised in M4 tests");
  }

  private static doubleBase64(inputJson: string): string {
    const parsed = JSON.parse(inputJson) as { dataBase64: string; dims: number[]; dtype: string };
    const bytes = Buffer.from(parsed.dataBase64, "base64");
    const values = new Float32Array(bytes.buffer, bytes.byteOffset, bytes.byteLength / 4);
    const doubled = Float32Array.from(values, (v) => v * 2);
    const out = Buffer.from(doubled.buffer, doubled.byteOffset, doubled.byteLength);
    return JSON.stringify({ dataBase64: out.toString("base64"), byteLength: out.length });
  }
  async sessionLeaseExecute(lease: number, inputJson: string): Promise<string> {
    this.record("sessionLeaseExecute", [lease, inputJson]);
    return FakeRuntimeNative.doubleBase64(inputJson);
  }
  async sessionExecute(session: number, inputJson: string): Promise<string> {
    this.record("sessionExecute", [session, inputJson]);
    return FakeRuntimeNative.doubleBase64(inputJson);
  }
}

const REGISTRY = { handle: 101 } as unknown as EdgeFlowModelRegistry;
const asModule = (fake: object) => fake as unknown as NativeEdgeFlowRuntimeModule;

test("M4 manager: open builds the config JSON, stats, pressure, shutdown and idempotent close", async () => {
  const native = new FakeRuntimeNative();
  const manager = await openSessionManager(
    {
      registry: REGISTRY,
      maxSessions: 2,
      memoryBudgetBytes: 64 * 1024 * 1024,
      safetyReserveBytes: 8 * 1024 * 1024,
      modelResidencyEstimateBytes: 2470068,
      workingSetEstimateBytes: 262144,
      quarantineFailureThreshold: 3,
    },
    asModule(native),
  );
  const config = JSON.parse(native.calls[0].args[0] as string) as Record<string, unknown>;
  assert.equal(config.registry, 101);
  assert.equal(config.maxSessions, 2);
  assert.equal(config.maxConcurrentExecutions, 1);
  assert.equal(config.memoryBudgetBytes, 64 * 1024 * 1024);

  const stats = await manager.stats();
  assert.equal(stats.sessionsReady, 1);
  assert.equal(stats.accountedBytes, 2470068 + 262144);
  await manager.applyMemoryPressure(25);
  await manager.shutdown();
  await manager.close();
  await manager.close();
  assert.deepEqual(native.destroyedManagers, [301]);
  await assert.rejects(
    () => manager.stats(),
    (error: unknown) => error instanceof EdgeFlowError && error.status === EdgeFlowStatus.invalidHandle,
  );
});

test("M4 session: open, info, specs, lease execute and release", async () => {
  const native = new FakeRuntimeNative();
  const manager = await openSessionManager(
    {
      registry: REGISTRY,
      memoryBudgetBytes: 64 * 1024 * 1024,
      safetyReserveBytes: 8 * 1024 * 1024,
      modelResidencyEstimateBytes: 2470068,
      workingSetEstimateBytes: 262144,
    },
    asModule(native),
  );
  const session = await manager.openSession(RESOLUTION, {
    devicePlatform: "ios-arm64",
    executionConfig: "sync-default",
    precision: "fp32",
    backend: "cpu",
  });
  const openCall = native.calls.find((c) => c.method === "sessionOpen")!;
  assert.equal(openCall.args[0], 301);
  assert.equal((JSON.parse(openCall.args[1] as string) as RuntimeResolution).modelId, "org.edgeflow.facemesh");
  assert.equal((JSON.parse(openCall.args[2] as string) as { devicePlatform: string }).devicePlatform, "ios-arm64");

  const info = await session.info();
  assert.equal(info.state, SESSION_STATE.ready);
  assert.equal(info.key.keyDigest, "ab".repeat(32));
  const inputSpec = await session.inputSpec();
  assert.deepEqual(inputSpec.dims, [1, 3, 192, 192]);
  const outputSpec = await session.outputSpec();
  assert.deepEqual(outputSpec.dims, [1, 1405]);

  const lease = await session.acquireLease();
  const result = await lease.execute({ dims: [2], data: new Float32Array([1.5, -2.25]) });
  assert.equal(result.byteLength, 8);
  assert.ok(Math.abs(result.data[0] - 3.0) < 1e-6);
  assert.ok(Math.abs(result.data[1] - -4.5) < 1e-6);
  const leaseCall = native.calls.find((c) => c.method === "sessionLeaseExecute")!;
  const sent = JSON.parse(leaseCall.args[1] as string) as { dtype: string; dims: number[]; dataBase64: string };
  assert.equal(sent.dtype, "float32");
  assert.deepEqual(sent.dims, [2]);
  assert.deepEqual(Array.from(Buffer.from(sent.dataBase64, "base64")), Array.from(Buffer.from(new Float32Array([1.5, -2.25]).buffer)));
  await lease.release();
  await lease.release();
  assert.deepEqual(native.releasedLeases, [501]);

  await session.close();
  await session.release();
  await session.release();
  assert.deepEqual(native.closedSessions, [401]);
  assert.deepEqual(native.releasedSessions, [401]);
  assert.equal(session.isClosed, true);
  await assert.rejects(
    () => session.info(),
    (error: unknown) => error instanceof EdgeFlowError && error.status === EdgeFlowStatus.invalidHandle,
  );
  await manager.close();
});

test("M4 session convenience execute and quarantine pass through", async () => {
  const native = new FakeRuntimeNative();
  const manager = await openSessionManager(
    {
      registry: REGISTRY,
      memoryBudgetBytes: 64 * 1024 * 1024,
      safetyReserveBytes: 8 * 1024 * 1024,
      modelResidencyEstimateBytes: 2470068,
      workingSetEstimateBytes: 262144,
    },
    asModule(native),
  );
  const session = await manager.openSession(RESOLUTION, {
    devicePlatform: "ios-arm64",
    executionConfig: "sync-default",
    precision: "fp32",
    backend: "cpu",
  });
  const out = await session.execute({ dims: [1], data: new Float32Array([4]) });
  assert.ok(Math.abs(out.data[0] - 8) < 1e-6);
  await session.quarantine("unsafe runtime failure");
  const call = native.calls.find((c) => c.method === "sessionQuarantine")!;
  assert.deepEqual(call.args, [401, "unsafe runtime failure"]);
  await manager.close();
});

test("M4 native status rejections map to EdgeFlowError and missing module reports notSupported", async () => {
  const raw = new FakeRuntimeNative();
  const native = wrapEdgeFlowRuntimeNative(raw as unknown as Record<string, any>);
  const manager = await openSessionManager(
    {
      registry: REGISTRY,
      memoryBudgetBytes: 64 * 1024 * 1024,
      safetyReserveBytes: 8 * 1024 * 1024,
      modelResidencyEstimateBytes: 2470068,
      workingSetEstimateBytes: 262144,
    },
    asModule(native),
  );
  raw.rejectWith = { code: 19, message: "pool full: quota exceeded" };
  await assert.rejects(
    () => manager.openSession(RESOLUTION, { devicePlatform: "ios", executionConfig: "c", precision: "fp32", backend: "cpu" }),
    (error: unknown) =>
      error instanceof EdgeFlowError && error.status === 19 && error.statusName === "busy" && error.message === "pool full: quota exceeded",
  );
  await manager.close();
  await assert.rejects(
    () => openSessionManager(
      {
        registry: REGISTRY,
        memoryBudgetBytes: 1,
        safetyReserveBytes: 0,
        modelResidencyEstimateBytes: 1,
        workingSetEstimateBytes: 1,
      },
      null,
    ),
    (error: unknown) => error instanceof EdgeFlowError && error.status === EdgeFlowStatus.notSupported,
  );
});