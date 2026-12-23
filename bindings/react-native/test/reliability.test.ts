// Host tests for the M9 reliability facade (EdgeFlowRuntime native module).
import test from "node:test";
import assert from "node:assert/strict";
import {
  ADAPTIVE_ACTION,
  BREAKER_OUTCOME,
  BREAKER_STATE,
  EdgeFlowError,
  EdgeFlowStatus,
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
} from "../src/index";
import type { FailureInfo, NativeEdgeFlowRuntimeModule } from "../src/index";

const ERROR = { status: 0, code: 0, field: "", message: "" };
const FAILURE: FailureInfo = {
  status: 6,
  failureClass: FAILURE_CLASS.timeout,
  retryable: true,
  idempotency: IDEMPOTENCY.idempotent,
  operation: OPERATION_BOUNDARY.execute,
  cleanupOwner: 10,
  recoveryHint: 1,
  userAction: 1,
  sideEffectsPossible: false,
  stableCode: 0,
  safeNativeCode: 0,
  safeNativeCategory: "",
  telemetryReason: 0,
  flags: 0,
};

function makeFake() {
  const calls: Array<{ method: string; args: unknown[] }> = [];
  const destroyed: number[] = [];
  const record = (method: string, args: unknown[]) => calls.push({ method, args });
  const raw = {
    reliabilityFailureClassify: async (status: number, contextJson: string) => {
      record("reliabilityFailureClassify", [status, contextJson]);
      return JSON.stringify({ status: 0, error: ERROR, info: FAILURE });
    },
    reliabilityRetryDecide: async (p: string, f: string, s: string) => {
      record("reliabilityRetryDecide", [p, f, s]);
      return JSON.stringify({
        status: 0,
        error: ERROR,
        decision: { action: RETRY_ACTION.retryAfter, reason: RETRY_REASON.allowed, nextAttempt: 2, backoffNs: 1000000, retryAtOffsetNs: 5000000, cleanupOwner: 10, flags: 0 },
      });
    },
    reliabilityEngineCreate: async (c: string) => {
      record("reliabilityEngineCreate", [c]);
      return 501;
    },
    reliabilityEngineDestroy: async (h: number) => {
      record("reliabilityEngineDestroy", [h]);
      destroyed.push(h);
    },
    reliabilityEngineAllow: async (h: number, scope: string, now: number) => {
      record("reliabilityEngineAllow", [h, scope, now]);
      return JSON.stringify({
        status: 0, error: ERROR,
        decision: { state: BREAKER_STATE.closed, allowed: true, probe: false, transitioned: false, reason: 1, failureCount: 0, cooldownRemainingNs: 0, nextAllowedNs: 0 },
      });
    },
    reliabilityEngineRecord: async (h: number, scope: string, outcome: number, now: number) => {
      record("reliabilityEngineRecord", [h, scope, outcome, now]);
      return JSON.stringify({
        status: 0, error: ERROR,
        record: { state: BREAKER_STATE.open, transitioned: true, reason: 6, failureCount: 3, probeSuccesses: 0, cooldownRemainingNs: 1000000000 },
      });
    },
    reliabilityEngineBreaker: async (h: number, scope: string, reset: boolean, now: number) => {
      record("reliabilityEngineBreaker", [h, scope, reset, now]);
      return JSON.stringify({
        status: 0, error: ERROR,
        info: { state: reset ? BREAKER_STATE.closed : BREAKER_STATE.open, failureCount: reset ? 0 : 3, probeSuccesses: 0, probesInFlight: 0, openedAtNs: 10, cooldownUntilNs: 20, policyVersion: 1 },
      });
    },
    reliabilityFallbackDecide: async (p: string, c: string, ctx: string) => {
      record("reliabilityFallbackDecide", [p, c, ctx]);
      return JSON.stringify({
        status: 0, error: ERROR,
        decision: {
          selected: true, selectedIndex: 1, reason: 2, stepId: "step-cpu", stepKind: FALLBACK_STEP_KIND.preferred, modelId: "org.edgeflow.facemesh",
          modelVersion: 1, variant: "fp32", manifestDigest: "1a7c".repeat(16), runtimeId: "executorch", backend: "cpu", precision: "fp32",
          semanticChange: false, qualityRank: 90, trigger: FALLBACK_TRIGGER.resourceRejected, triggerStatus: 16, triggerFailureClass: FAILURE_CLASS.resource,
          rejectedCount: 1, rejectedIndices: [0], rejectedReasons: [11], flags: 0,
        },
      });
    },
    reliabilityFallbackRecovery: async (p: string, idx: number, eligible: boolean, since: number, now: number) => {
      record("reliabilityFallbackRecovery", [p, idx, eligible, since, now]);
      return JSON.stringify({ status: 0, error: ERROR, decision: { restorePreferred: false, keepCurrent: true, reason: 3, dwellRemainingNs: 500 } });
    },
    reliabilityAdaptiveEvaluate: async (p: string, s: string, st: string) => {
      record("reliabilityAdaptiveEvaluate", [p, s, st]);
      return JSON.stringify({
        status: 0, error: ERROR,
        decision: {
          action: ADAPTIVE_ACTION.hold, currentLevel: 0, proposedLevel: 0, backgroundConcurrency: 2, deferBestEffort: false, transitioned: false,
          reason: 7, flags: 1, dwellRemainingNs: 0, policyVersion: 1,
          nextState: { policyVersion: 1, level: 0, levelSinceNs: 0, pendingLevel: 0, pendingSinceValid: false, pendingSinceNs: 0, lastSnapshotNs: 5, sequence: 0 },
        },
      });
    },
    reliabilityPublishAttempt: async (e: string) => {
      record("reliabilityPublishAttempt", [e]);
      return JSON.stringify({ status: 0, error: ERROR });
    },
  };
  return { native: raw as unknown as NativeEdgeFlowRuntimeModule, calls, destroyed };
}

test("M9 classification, retry decision and attempt publication forward JSON and map results", async () => {
  const f = makeFake();
  const classified = await classifyFailure(6, { operation: OPERATION_BOUNDARY.execute, idempotency: IDEMPOTENCY.idempotent }, f.native);
  assert.equal(classified.info?.failureClass, FAILURE_CLASS.timeout);
  assert.equal(classified.info?.retryable, true);
  const ctx = JSON.parse(f.calls[0].args[1] as string) as { operation: number };
  assert.equal(ctx.operation, OPERATION_BOUNDARY.execute);

  const retried = await decideRetry(
    { maxAttempts: 3, initialBackoffNs: 1000, maxBackoffNs: 100000 },
    classified.info!,
    { attemptsDone: 1, elapsedNs: 4000000 },
    f.native,
  );
  assert.equal(retried.decision?.action, RETRY_ACTION.retryAfter);
  assert.equal(retried.decision?.nextAttempt, 2);
  const policy = JSON.parse(f.calls.find((c) => c.method === "reliabilityRetryDecide")!.args[0] as string) as { jitterPolicy: number; maxAttempts: number };
  assert.equal(policy.jitterPolicy, 1);
  assert.equal(policy.maxAttempts, 3);

  const published = await publishAttempt({ kind: 1, action: 1, reason: 1, attemptsDone: 1, status: 6, runId: 7 }, f.native);
  assert.equal(published.status, 0);
  assert.equal((JSON.parse(f.calls.find((c) => c.method === "reliabilityPublishAttempt")!.args[0] as string) as { kind: number }).kind, 1);
});

test("M9 reliability engine: create, breaker allow/record, info/reset and idempotent close", async () => {
  const f = makeFake();
  const engine = await openReliabilityEngine({ failureThreshold: 3, cooldownNs: 1_000_000_000 }, f.native);
  const cfg = JSON.parse(f.calls[0].args[0] as string) as { failureThreshold: number; halfOpenProbeLimit: number };
  assert.equal(cfg.failureThreshold, 3);
  assert.equal(cfg.halfOpenProbeLimit, 1);

  const allowed = await engine.allow("org.edgeflow.facemesh", 1000);
  assert.equal(allowed.decision?.allowed, true);
  const recorded = await engine.record("org.edgeflow.facemesh", BREAKER_OUTCOME.failureTransient, 2000);
  assert.equal(recorded.record?.state, BREAKER_STATE.open);
  assert.equal(recorded.record?.failureCount, 3);
  const info = await engine.breaker("org.edgeflow.facemesh");
  assert.equal(info.info?.state, BREAKER_STATE.open);
  const reset = await engine.resetBreaker("org.edgeflow.facemesh", 3000);
  assert.equal(reset.info?.state, BREAKER_STATE.closed);
  assert.equal(f.calls.filter((c) => c.method === "reliabilityEngineBreaker").some((c) => c.args[2] === true), true);

  await engine.close();
  await engine.close();
  assert.deepEqual(f.destroyed, [501]);
  await assert.rejects(
    () => engine.allow("x", 1),
    (error: unknown) => error instanceof EdgeFlowError && error.status === EdgeFlowStatus.invalidHandle,
  );
});

test("M9 fallback ladder, recovery dwell and adaptive evaluation forward inputs and return decisions", async () => {
  const f = makeFake();
  const ladder = await decideFallback(
    { allowFallback: true, allowQualityReduction: true, minQualityRank: 50 },
    [
      { stepId: "step-gpu", stepKind: FALLBACK_STEP_KIND.preferred, modelId: "org.edgeflow.facemesh", modelVersion: 1, variant: "fp32", manifestDigest: "1a7c".repeat(16), runtimeId: "executorch", backend: "gpu", precision: "fp32", compatible: 2, trusted: true, contractMatches: true, available: true, qualityRank: 100 },
      { stepId: "step-cpu", stepKind: FALLBACK_STEP_KIND.cpuBackend, modelId: "org.edgeflow.facemesh", modelVersion: 1, variant: "fp32", manifestDigest: "1a7c".repeat(16), runtimeId: "executorch", backend: "cpu", precision: "fp32", compatible: 1, trusted: true, contractMatches: true, available: true, qualityRank: 90 },
    ],
    { trigger: FALLBACK_TRIGGER.resourceRejected, triggerStatus: 16, triggerFailureClass: FAILURE_CLASS.resource },
    f.native,
  );
  assert.equal(ladder.decision?.selected, true);
  assert.equal(ladder.decision?.selectedIndex, 1);
  assert.equal(ladder.decision?.stepId, "step-cpu");
  assert.deepEqual(ladder.decision?.rejectedIndices, [0]);
  const candidates = JSON.parse(f.calls.find((c) => c.method === "reliabilityFallbackDecide")!.args[1] as string) as Array<{ stepId: string }>;
  assert.equal(candidates[1].stepId, "step-cpu");

  const recovery = await decideFallbackRecovery(
    { recoveryDwellNs: 5000 },
    { currentSelectedIndex: 1, preferredEligible: true, eligibleSinceNs: 1000, nowNs: 2000 },
    f.native,
  );
  assert.equal(recovery.decision?.restorePreferred, false);
  assert.equal(recovery.decision?.dwellRemainingNs, 500);

  const adaptive = await evaluateAdaptive(
    { maxBackgroundConcurrency: 2, reducedBackgroundConcurrency: 1, signalMaxAgeNs: 1000000, seriousDwellNs: 10, criticalDwellNs: 10, recoveryDwellNs: 10 },
    {
      timestampMonotonicNs: 5, workloadClass: 2, windowNs: 100000,
      thermal: { value: 1, source: 2, confidence: 80, freshness: 1, ageNs: 10 },
      queueLatency: { value: 1, source: 3, confidence: 80, freshness: 1, ageNs: 10 },
      admissionPressure: { value: 1, source: 3, confidence: 80, freshness: 1, ageNs: 10 },
      memoryPressure: { value: 1, source: 1, confidence: 80, freshness: 1, ageNs: 10 },
    },
    { level: 0 },
    f.native,
  );
  assert.equal(adaptive.decision?.action, ADAPTIVE_ACTION.hold);
  assert.equal(adaptive.decision?.nextState.level, 0);
});

test("M9 engine create failure surfaces typed EdgeFlowError", async () => {
  const raw = {
    reliabilityEngineCreate: async () => JSON.stringify({ status: 1, error: { status: 1, code: 3, field: "failure_threshold", message: "invalid policy" }, engine: 0 }),
  };
  await assert.rejects(
    () => openReliabilityEngine({}, raw as unknown as NativeEdgeFlowRuntimeModule),
    (error: unknown) => error instanceof EdgeFlowError && error.status === 1 && error.message === "invalid policy",
  );
});
