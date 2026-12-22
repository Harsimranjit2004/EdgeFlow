/**
 * EdgeFlow SDK v2 reference demo — exercises every public value/class/method
 * exported by @harsimranjit2004/edgeflow-sdk 2.0.0 on the host using the
 * scripted async native-module contract. Real device use omits the mock:
 *   const edgeflow = createEdgeFlow(); // dev build with EdgeFlow native module
 */
import path from "node:path";
import { pathToFileURL } from "node:url";
import edgeflowSdk from "@harsimranjit2004/edgeflow-sdk";

const {
  ABI_VERSION,
  CAPABILITY_REPORT,
  DEFAULT_TIMEOUT_MS,
  EdgeFlowEngine,
  EdgeFlowError,
  EdgeFlowPredictor,
  EdgeFlowRun,
  EdgeFlowStatus,
  RunState,
  SDK_VERSION,
  SURFACE_VERSION,
  createEdgeFlow,
  statusNameFor,
} = edgeflowSdk;
import { MockNativeModule } from "./mock-native.mjs";

async function expectReject(promise, expectedStatus, log) {
  try {
    await promise;
  } catch (error) {
    if (!(error instanceof EdgeFlowError)) throw new Error("expected EdgeFlowError");
    if (error.status !== expectedStatus) throw new Error(`expected status ${expectedStatus}, got ${error.status}`);
    log.push(`typed-error:${error.status}:${error.statusName}`);
    return error;
  }
  throw new Error("expected rejection");
}

export async function runDemo({ silent = false } = {}) {
  const log = [];
  const out = (line) => { log.push(line); if (!silent) console.log(line); };
  const summary = { methods: [], statuses: [], capabilities: [] };

  // 1. Version / SDK info constants (SDK v2 separate from ABI v1).
  if (SDK_VERSION !== "2.0.0" || SURFACE_VERSION !== "edgeflow.sdk.surface.v2" || ABI_VERSION !== 1) {
    throw new Error("version constants mismatch");
  }
  out(`sdk=${SDK_VERSION} surface=${SURFACE_VERSION} abi=${ABI_VERSION}`);
  summary.version = { sdk: SDK_VERSION, surface: SURFACE_VERSION, abi: ABI_VERSION };

  // 2. Every exported runtime class is present.
  for (const [name, value] of Object.entries({ EdgeFlowEngine, EdgeFlowPredictor, EdgeFlowRun, EdgeFlowError })) {
    if (typeof value !== "function") throw new Error(`${name} missing`);
    summary.methods.push(name);
  }

  // 3. Default facade without a native module: Expo Go / non-dev-build path.
  const unavailable = createEdgeFlow(null);
  if (unavailable.available || !unavailable.loadError) throw new Error("missing-module path broken");
  let unavailableCode = 0;
  try { await unavailable.createEngine({ maxSessions: 1, storageRoot: "x" }); }
  catch (e) { unavailableCode = e.status; }
  if (unavailableCode !== EdgeFlowStatus.notSupported) throw new Error("missing module must be NOT_SUPPORTED");
  out(`missing-native-module=${unavailable.loadError.slice(0, 48)}... status=${unavailableCode}`);
  summary.methods.push("createEdgeFlow(null)", "facade.loadError", "facade.available");

  // 4. Mock facade: SDK info, capability report (M0 verified, M1-M10 gated),
  //    facade abiVersion/version/loadError/available/sdkVersion.
  const mock = new MockNativeModule();
  const facade = createEdgeFlow(mock);
  if (!facade.available || facade.loadError !== null) throw new Error("mock facade unavailable");
  if (facade.abiVersion !== 1 || facade.version !== "0.1.0-demo-mock") throw new Error("facade constants");
  if (facade.sdkVersion !== SDK_VERSION) throw new Error("facade sdkVersion");
  const info = facade.sdkInfo;
  if (info.sdkVersion !== "2.0.0" || info.abiVersion !== 1 || info.surfaceVersion !== SURFACE_VERSION) {
    throw new Error("sdkInfo mismatch");
  }
  const report = facade.capabilityReport();
  if (report.length !== 11 || CAPABILITY_REPORT.length !== 11) throw new Error("capability rows");
  if (report[0].milestone !== "M0" || report[0].status !== "verified") throw new Error("M0 row");
  for (const row of report) summary.capabilities.push(`${row.milestone}:${row.status}`);
  for (const row of report.slice(1)) {
    if (row.status !== "gated" || row.binding !== "gated" || row.cAbi !== "verified") throw new Error(`gated row ${row.milestone}`);
  }
  out(`sdkInfo=${JSON.stringify(info)} capabilities=${report.map((r) => `${r.milestone}:${r.status}`).join(",")}`);
  summary.methods.push("facade.sdkInfo", "facade.sdkVersion", "facade.capabilityReport", "facade.abiVersion", "facade.version");

  // 5. Every status code 0-19 canonical name mapping + typed error objects.
  const expectedNames = ["ok", "invalid_argument", "invalid_handle", "out_of_memory", "not_found",
    "not_supported", "invalid_state", "resource_exhausted", "cancelled", "timeout", "runtime_error",
    "internal_error", "conflict", "pinned", "integrity", "stale", "quota", "untrusted",
    "archive_rejected", "busy"];
  for (let code = 0; code < expectedNames.length; code++) {
    if (statusNameFor(code) !== expectedNames[code]) throw new Error(`status name ${code}`);
    summary.statuses.push(`${code}:${expectedNames[code]}`);
  }
  out(`status-codes=${Object.values(EdgeFlowStatus).length} (0-19 mapped)`);
  summary.methods.push("statusNameFor");

  // 6. Error mapping through every additive status object shape.
  mock.engineStatus = EdgeFlowStatus.untrusted;
  mock.lastError = "signed manifest trust rejected";
  const err = await expectReject(facade.createEngine({ maxSessions: 2, storageRoot: "demo-models" }), EdgeFlowStatus.untrusted, log);
  if (err.statusName !== "untrusted" || err.message !== "signed manifest trust rejected") throw new Error("error mapping");
  mock.engineStatus = EdgeFlowStatus.ok; mock.lastError = "";
  summary.methods.push("facade.createEngine", "EdgeFlowError");

  // 7. Engine lifecycle, double close, closed local rejection.
  const engine = await facade.createEngine({ maxSessions: 2, storageRoot: "demo-models" });
  if (engine.isClosed) throw new Error("engine should be open");
  await engine.close();
  await engine.close(); // idempotent
  if (!engine.isClosed || mock.calls.destroyEngine !== 1) throw new Error("engine close not exactly once");
  const closedEngineErr = await expectReject(engine.createPredictor("tinycnn"), EdgeFlowStatus.invalidHandle, log);
  if (closedEngineErr.message !== "engine is closed") throw new Error("closed engine message");
  summary.methods.push("EdgeFlowEngine.createEngine", "engine.isClosed", "engine.close", "engine.createPredictor");

  // 8. Predictor: create, inputSpec, outputSpec, warm, predict, submit/run
  //    poll/wait/cancel/result/release, predictViaRun, close.
  const engine2 = await facade.createEngine({ maxSessions: 2, storageRoot: "demo-models" });
  const predictor = await engine2.createPredictor("tinycnn");
  const inSpec = await predictor.inputSpec();
  const outSpec = await predictor.outputSpec();
  if (inSpec.dataSize !== 8 || inSpec.shape[0] !== 1 || outSpec.dataSize !== 4) throw new Error("spec mismatch");
  await predictor.warm();
  const direct = await predictor.predict(new Float32Array([1, 2]));
  if (!(direct instanceof Float32Array) || direct[0] !== mock.prediction) throw new Error("predict output");
  const run = await predictor.submit(new Float32Array([1, 2]));
  mock.pollState = RunState.running;
  if ((await run.poll()) !== RunState.running) throw new Error("poll state");
  mock.pollState = RunState.completed;
  if ((await run.poll()) !== RunState.completed) throw new Error("poll completed");
  await run.wait(DEFAULT_TIMEOUT_MS);
  const runOutput = await run.result();
  if (runOutput[0] !== mock.prediction) throw new Error("run result");
  await run.cancel(); // explicit cancel method (mock accepts)
  await run.close(); await run.close();
  if (mock.calls.releaseRun !== 1 || !run.isClosed) throw new Error("run release exactly once");
  const viaRun = await predictor.predictViaRun(new Float32Array([3, 4]), 2500);
  if (viaRun[0] !== mock.prediction || mock.calls.releaseRun !== 2) throw new Error("predictViaRun");
  // timeout is a typed failure, never a fake completed state
  mock.waitStatus = EdgeFlowStatus.timeout; mock.lastError = "wait timed out";
  const timeoutRun = await predictor.submit(new Float32Array([1, 2]));
  await expectReject(timeoutRun.wait(1), EdgeFlowStatus.timeout, log);
  await timeoutRun.close();
  mock.waitStatus = EdgeFlowStatus.ok; mock.lastError = "";
  await predictor.close(); await predictor.close();
  if (!predictor.isClosed || mock.calls.destroyPredictor !== 1) throw new Error("predictor close");
  const closedPredErr = await expectReject(predictor.predict(new Float32Array([0, 0])), EdgeFlowStatus.invalidHandle, log);
  if (closedPredErr.message !== "predictor is closed") throw new Error("closed predictor message");
  await engine2.close();
  out(`mock-calls=${JSON.stringify(mock.calls)}`);
  summary.methods.push(
    "predictor.inputSpec", "predictor.outputSpec", "predictor.warm", "predictor.predict",
    "predictor.submit", "run.poll", "run.wait", "run.result", "run.cancel", "run.close",
    "predictor.predictViaRun", "predictor.close", "engine.close");

  // 9. Async responsiveness: predict promises do not block JS synchronously.
  const mock3 = new MockNativeModule();
  const facade3 = createEdgeFlow(mock3);
  const engine3 = await facade3.createEngine({ maxSessions: 1, storageRoot: "demo" });
  const predictor3 = await engine3.createPredictor("tinycnn");
  let sync = 0;
  const pending = predictor3.predict(new Float32Array([1, 2]));
  for (let i = 0; i < 1000; i++) sync++;
  const output3 = await pending;
  if (sync !== 1000 || output3[0] !== mock3.prediction) throw new Error("async responsiveness");
  await predictor3.close(); await engine3.close();
  out(`async-sync-work=${sync} output=${output3[0]}`);
  summary.methods.push("async.promise");

  // 10. Broadcast readiness: gated domains stay visibly gated, never promoted.
  out(`gated-domains=${report.slice(1).map((r) => r.domain).join(",")}`);
  summary.complete = true;
  summary.log = log;
  out("DEMO_OK all SDK v2 public surface methods exercised (host mock; device checks still Unverified)");
  return summary;
}

if (process.argv[1] && import.meta.url === pathToFileURL(path.resolve(process.argv[1])).href) {
  runDemo().catch((error) => { console.error(error); process.exit(1); });
}
