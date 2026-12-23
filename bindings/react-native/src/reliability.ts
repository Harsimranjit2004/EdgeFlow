// M9 reliability over the frozen C ABI (additive v1; ABI version unchanged).
//
// Failure taxonomy with owner/recovery hints, bounded deterministic retries,
// scoped circuit breakers, explicit approved fallback ladders with recovery
// dwell, pure adaptive signal evaluation (proposals only) and privacy-safe M7
// attempt publication. Decisions are data: structured failures resolve with
// {status, error, ...} rather than throwing; only transport errors reject.
import { EdgeFlowError, EdgeFlowStatus } from "./types";
import { closedHandleError, requireRuntimeNativeModule } from "./sessions";
import type { NativeEdgeFlowRuntimeModule } from "./sessions";

export const FAILURE_CLASS = {
  unknown: 0, transient: 1, permanent: 2, policy: 3, capabilityUnknown: 4, cancellation: 5,
  timeout: 6, resource: 7, trust: 8, runtime: 9, graph: 10, lifecycle: 11, fatalInvariant: 12,
} as const;
export const OPERATION_BOUNDARY = {
  unknown: 0, modelImport: 1, modelVerify: 2, resolveModel: 3, resolvePredictor: 4, sessionLoad: 5,
  resourceReserve: 6, queueAdmission: 7, execute: 8, outputTransfer: 9, graphNode: 10, graphMerge: 11,
  export: 12, appLifecycle: 13, cleanup: 14,
} as const;
export const IDEMPOTENCY = { unknown: 0, idempotent: 1, compensatable: 2, nonRetryable: 3 } as const;
export const RETRY_ACTION = {
  noRetry: 0, retryAfter: 1, stopAttemptBudget: 2, stopDeadline: 3, stopCancelled: 4,
  stopBreakerOpen: 5, stopNonIdempotent: 6, stopUnknownFailure: 7, stopFatal: 8, stopPolicy: 9,
} as const;
export const RETRY_REASON = {
  none: 0, allowed: 1, attemptLimit: 2, deadline: 3, cancelled: 4, breakerOpen: 5, nonIdempotent: 6,
  sideEffectsUncommittedUnknown: 7, unknownFailure: 8, fatal: 9, notRetryableClass: 10,
  policyInvalid: 11, compensationRequired: 12,
} as const;
export const BREAKER_STATE = { closed: 0, open: 1, halfOpen: 2 } as const;
export const BREAKER_OUTCOME = {
  success: 1, failureTransient: 2, failurePermanent: 3, timeout: 4, cancelled: 5,
  expectedUnsupported: 6, callerInvalid: 7, unknown: 8,
} as const;
export const FALLBACK_STEP_KIND = {
  preferred: 1, safeFallback: 2, cpuBackend: 3, lowerPrecision: 4, lowerQuality: 5, alternativeModel: 6,
} as const;
export const FALLBACK_TRIGGER = {
  unsupported: 1, resourceRejected: 2, repeatedFailure: 3, pressure: 4, breakerOpen: 5,
} as const;
export const ADAPTIVE_ACTION = { none: 0, proposeDownshift: 1, proposeUpshift: 2, hold: 3, dwellPending: 4 } as const;
export const ADAPTIVE_REASON = {
  none: 0, nominal: 1, highLoad: 2, thermalSerious: 3, thermalCritical: 4, memoryPressure: 5, signalConflict: 6,
  signalUnknown: 7, signalStale: 8, dwellPending: 9, recoveryDwellPending: 10, recoveryDwellMet: 11,
  stayDegraded: 12, deferNotAllowed: 13, timeRegression: 14, unknownBlocksUpshift: 15,
} as const;

export interface ReliabilityError {
  readonly status: number;
  readonly code: number;
  readonly field: string;
  readonly message: string;
}

export interface FailureContext {
  readonly operation?: number;
  readonly idempotency?: number;
  readonly sideEffectsPossible?: boolean;
  readonly stableCode?: number;
  readonly nativeCode?: number;
  readonly nativeCategory?: string;
  readonly flags?: number;
}

export interface FailureInfo {
  readonly status: number;
  readonly failureClass: number;
  readonly retryable: boolean;
  readonly idempotency: number;
  readonly operation: number;
  readonly cleanupOwner: number;
  readonly recoveryHint: number;
  readonly userAction: number;
  readonly sideEffectsPossible: boolean;
  readonly stableCode: number;
  readonly safeNativeCode: number;
  readonly safeNativeCategory: string;
  readonly telemetryReason: number;
  readonly flags: number;
}

export interface FailureClassifyResult {
  readonly status: number;
  readonly error: ReliabilityError;
  readonly info?: FailureInfo;
}

export interface RetryPolicy {
  readonly policyVersion?: number;
  readonly maxAttempts: number;
  readonly totalTimeBudgetNs?: number;
  readonly initialBackoffNs: number;
  readonly maxBackoffNs: number;
  readonly jitterPolicy?: number;
  readonly allowCompensatableRetry?: boolean;
}

export interface RetryState {
  readonly attemptsDone: number;
  readonly cancelled?: boolean;
  readonly breakerOpen?: boolean;
  readonly policyVersion?: number;
  readonly elapsedNs?: number;
}

export interface RetryDecision {
  readonly action: number;
  readonly reason: number;
  readonly nextAttempt: number;
  readonly backoffNs: number;
  readonly retryAtOffsetNs: number;
  readonly cleanupOwner: number;
  readonly flags: number;
}

export interface RetryDecisionResult {
  readonly status: number;
  readonly error: ReliabilityError;
  readonly decision?: RetryDecision;
}

export interface BreakerDecision {
  readonly state: number;
  readonly allowed: boolean;
  readonly probe: boolean;
  readonly transitioned: boolean;
  readonly reason: number;
  readonly failureCount: number;
  readonly cooldownRemainingNs: number;
  readonly nextAllowedNs: number;
}

export interface BreakerRecord {
  readonly state: number;
  readonly transitioned: boolean;
  readonly reason: number;
  readonly failureCount: number;
  readonly probeSuccesses: number;
  readonly cooldownRemainingNs: number;
}

export interface BreakerInfo {
  readonly state: number;
  readonly failureCount: number;
  readonly probeSuccesses: number;
  readonly probesInFlight: number;
  readonly openedAtNs: number;
  readonly cooldownUntilNs: number;
  readonly policyVersion: number;
}

export interface BreakerDecisionResult {
  readonly status: number;
  readonly error: ReliabilityError;
  readonly decision?: BreakerDecision;
}

export interface BreakerRecordResult {
  readonly status: number;
  readonly error: ReliabilityError;
  readonly record?: BreakerRecord;
}

export interface BreakerInfoResult {
  readonly status: number;
  readonly error: ReliabilityError;
  readonly info?: BreakerInfo;
}

export interface ReliabilityEngineConfig {
  readonly policyVersion?: number;
  readonly failureThreshold?: number;
  readonly failureWindowNs?: number;
  readonly cooldownNs?: number;
  readonly halfOpenProbeLimit?: number;
  readonly halfOpenSuccessesRequired?: number;
  readonly maxScopes?: number;
}

export interface FallbackPolicy {
  readonly policyVersion?: number;
  readonly allowFallback?: boolean;
  readonly allowSemanticChange?: boolean;
  readonly allowQualityReduction?: boolean;
  readonly allowedStepMask?: number;
  readonly minQualityRank?: number;
  readonly recoveryDwellNs?: number;
}

export interface FallbackCandidate {
  readonly stepId: string;
  readonly stepKind: number;
  readonly modelId: string;
  readonly modelVersion: number;
  readonly variant: string;
  readonly manifestDigest: string;
  readonly runtimeId: string;
  readonly backend: string;
  readonly precision: string;
  readonly compatible: number;
  readonly trusted: boolean;
  readonly contractMatches: boolean;
  readonly available: boolean;
  readonly staleSnapshot?: boolean;
  readonly semanticChange?: boolean;
  readonly qualityRank: number;
}

export interface FallbackContext {
  readonly trigger: number;
  readonly triggerStatus?: number;
  readonly triggerFailureClass?: number;
}

export interface FallbackDecision {
  readonly selected: boolean;
  readonly selectedIndex: number;
  readonly reason: number;
  readonly stepId: string;
  readonly stepKind: number;
  readonly modelId: string;
  readonly modelVersion: number;
  readonly variant: string;
  readonly manifestDigest: string;
  readonly runtimeId: string;
  readonly backend: string;
  readonly precision: string;
  readonly semanticChange: boolean;
  readonly qualityRank: number;
  readonly trigger: number;
  readonly triggerStatus: number;
  readonly triggerFailureClass: number;
  readonly rejectedCount: number;
  readonly rejectedIndices: number[];
  readonly rejectedReasons: number[];
  readonly flags: number;
}

export interface FallbackDecisionResult {
  readonly status: number;
  readonly error: ReliabilityError;
  readonly decision?: FallbackDecision;
}

export interface FallbackRecoveryDecision {
  readonly restorePreferred: boolean;
  readonly keepCurrent: boolean;
  readonly reason: number;
  readonly dwellRemainingNs: number;
}

export interface FallbackRecoveryResult {
  readonly status: number;
  readonly error: ReliabilityError;
  readonly decision?: FallbackRecoveryDecision;
}

export interface AdaptiveSignal {
  readonly value: number;
  readonly source?: number;
  readonly confidence?: number;
  readonly freshness?: number;
  readonly ageNs?: number;
}

export interface AdaptiveSnapshot {
  readonly timestampMonotonicNs: number;
  readonly workloadClass: number;
  readonly windowNs: number;
  readonly thermal: AdaptiveSignal;
  readonly queueLatency: AdaptiveSignal;
  readonly admissionPressure: AdaptiveSignal;
  readonly memoryPressure: AdaptiveSignal;
}

export interface AdaptivePolicy {
  readonly policyVersion?: number;
  readonly maxBackgroundConcurrency: number;
  readonly reducedBackgroundConcurrency: number;
  readonly allowDeferBestEffort?: boolean;
  readonly minSignalConfidence?: number;
  readonly signalMaxAgeNs: number;
  readonly seriousDwellNs: number;
  readonly criticalDwellNs: number;
  readonly recoveryDwellNs: number;
}

export interface AdaptiveState {
  readonly policyVersion?: number;
  readonly level: number;
  readonly levelSinceNs?: number;
  readonly pendingLevel?: number;
  readonly pendingSinceValid?: boolean;
  readonly pendingSinceNs?: number;
  readonly lastSnapshotNs?: number;
  readonly sequence?: number;
}

export interface AdaptiveDecision {
  readonly action: number;
  readonly currentLevel: number;
  readonly proposedLevel: number;
  readonly backgroundConcurrency: number;
  readonly deferBestEffort: boolean;
  readonly transitioned: boolean;
  readonly reason: number;
  readonly flags: number;
  readonly dwellRemainingNs: number;
  readonly policyVersion: number;
  readonly nextState: AdaptiveState;
}

export interface AdaptiveDecisionResult {
  readonly status: number;
  readonly error: ReliabilityError;
  readonly decision?: AdaptiveDecision;
}

export interface AttemptEvent {
  readonly kind: number;
  readonly action?: number;
  readonly reason?: number;
  readonly failureClass?: number;
  readonly attemptsDone?: number;
  readonly status?: number;
  readonly runId?: number;
  readonly traceId?: number;
  readonly spanId?: number;
  readonly parentSpanId?: number;
  readonly nodeId?: number;
  readonly taskId?: number;
  readonly sessionId?: number;
  readonly durationNs?: number;
  readonly modelDigest?: string;
  readonly runtimeId?: string;
  readonly runtimeBuild?: string;
}

export interface ReliabilityStatusResult {
  readonly status: number;
  readonly error: ReliabilityError;
}

function parseResult<T>(text: string): T {
  return JSON.parse(text) as T;
}

export async function classifyFailure(
  status: number,
  context?: FailureContext,
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<FailureClassifyResult> {
  return parseResult<FailureClassifyResult>(
    await requireRuntimeNativeModule(native).reliabilityFailureClassify(status, context ? JSON.stringify(context) : ""),
  );
}

export async function decideRetry(
  policy: RetryPolicy,
  failure: FailureInfo,
  state: RetryState,
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<RetryDecisionResult> {
  return parseResult<RetryDecisionResult>(
    await requireRuntimeNativeModule(native).reliabilityRetryDecide(
      JSON.stringify({ jitterPolicy: 1, ...policy }),
      JSON.stringify(failure),
      JSON.stringify(state),
    ),
  );
}

export async function decideFallback(
  policy: FallbackPolicy,
  candidates: FallbackCandidate[],
  context: FallbackContext,
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<FallbackDecisionResult> {
  return parseResult<FallbackDecisionResult>(
    await requireRuntimeNativeModule(native).reliabilityFallbackDecide(
      JSON.stringify(policy),
      JSON.stringify(candidates),
      JSON.stringify(context),
    ),
  );
}

export async function decideFallbackRecovery(
  policy: FallbackPolicy,
  query: { currentSelectedIndex: number; preferredEligible: boolean; eligibleSinceNs: number; nowNs: number },
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<FallbackRecoveryResult> {
  return parseResult<FallbackRecoveryResult>(
    await requireRuntimeNativeModule(native).reliabilityFallbackRecovery(
      JSON.stringify(policy),
      query.currentSelectedIndex,
      query.preferredEligible,
      query.eligibleSinceNs,
      query.nowNs,
    ),
  );
}

export async function evaluateAdaptive(
  policy: AdaptivePolicy,
  snapshot: AdaptiveSnapshot,
  state: AdaptiveState,
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<AdaptiveDecisionResult> {
  return parseResult<AdaptiveDecisionResult>(
    await requireRuntimeNativeModule(native).reliabilityAdaptiveEvaluate(
      JSON.stringify(policy),
      JSON.stringify(snapshot),
      JSON.stringify(state),
    ),
  );
}

export async function publishAttempt(
  event: AttemptEvent,
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<ReliabilityStatusResult> {
  return parseResult<ReliabilityStatusResult>(
    await requireRuntimeNativeModule(native).reliabilityPublishAttempt(JSON.stringify(event)),
  );
}

/** Closeable owner of one M9 reliability engine (scoped circuit breakers). */
export class EdgeFlowReliabilityEngine {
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
    if (this.handleValue === null) throw closedHandleError("reliability engine");
    return this.handleValue;
  }

  async allow(scopeKey: string, nowNs: number): Promise<BreakerDecisionResult> {
    return parseResult<BreakerDecisionResult>(
      await this.native.reliabilityEngineAllow(this.handle(), scopeKey, nowNs),
    );
  }

  async record(scopeKey: string, outcome: number, nowNs: number): Promise<BreakerRecordResult> {
    return parseResult<BreakerRecordResult>(
      await this.native.reliabilityEngineRecord(this.handle(), scopeKey, outcome, nowNs),
    );
  }

  async breaker(scopeKey: string): Promise<BreakerInfoResult> {
    return parseResult<BreakerInfoResult>(
      await this.native.reliabilityEngineBreaker(this.handle(), scopeKey, false, 0),
    );
  }

  async resetBreaker(scopeKey: string, nowNs: number): Promise<BreakerInfoResult> {
    return parseResult<BreakerInfoResult>(
      await this.native.reliabilityEngineBreaker(this.handle(), scopeKey, true, nowNs),
    );
  }

  async close(): Promise<void> {
    const current = this.handleValue;
    if (current === null) return;
    this.handleValue = null;
    await this.native.reliabilityEngineDestroy(current);
  }
}

export async function openReliabilityEngine(
  config: ReliabilityEngineConfig = {},
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<EdgeFlowReliabilityEngine> {
  const module = requireRuntimeNativeModule(native);
  const payload = {
    policyVersion: config.policyVersion ?? 1,
    failureThreshold: config.failureThreshold ?? 3,
    failureWindowNs: config.failureWindowNs ?? 0,
    cooldownNs: config.cooldownNs ?? 1_000_000_000,
    halfOpenProbeLimit: config.halfOpenProbeLimit ?? 1,
    halfOpenSuccessesRequired: config.halfOpenSuccessesRequired ?? 1,
    maxScopes: config.maxScopes ?? 8,
  };
  const raw = await module.reliabilityEngineCreate(JSON.stringify(payload));
  if (typeof raw === "number") {
    if (raw === 0) {
      throw new EdgeFlowError(EdgeFlowStatus.internalError, "internal_error", "reliability engine create returned no handle");
    }
    return new EdgeFlowReliabilityEngine(module, raw);
  }
  const parsed = parseResult<{ status: number; error: ReliabilityError; engine: number }>(raw);
  throw new EdgeFlowError(parsed.status, "reliability_error", parsed.error?.message ?? "reliability engine create failed");
}
