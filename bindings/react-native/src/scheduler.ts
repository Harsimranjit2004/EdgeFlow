// M5 scheduler & admission over the frozen C ABI (additive v1; ABI version unchanged).
//
// One global scheduler owns bounded per-class queues + a fixed worker set with a
// deterministic policy (class bands, priority, capped aging, FIFO). Admission is
// decided before side effects: rejected submissions resolve with `accepted: false`,
// the stable outcome/reason pair and a detail string instead of throwing. Tasks may
// carry an M4 session + tensor input and then execute on the M5 worker through the
// session's lease/execute path; tasks without a session are metadata/no-op probes.
import { EdgeFlowError, EdgeFlowStatus } from "./types";
import {
  closedHandleError,
  decodeFloat32TensorWire,
  encodeFloat32TensorWire,
  getRuntimeNativeModule,
  requireRuntimeNativeModule,
} from "./sessions";
import type {
  EdgeFlowSession,
  EdgeFlowSessionManager,
  Float32TensorInput,
  Float32TensorOutput,
  NativeEdgeFlowRuntimeModule,
  SessionManagerOptions,
} from "./sessions";

export const TASK_CLASS = {
  background: 1,
  interactive: 2,
  system: 3,
} as const;

export const TASK_POLICY_MODE = {
  strict: 1,
  bestEffort: 2,
} as const;

export const SCHEDULER_OUTCOME = {
  admit: 1,
  queue: 2,
  defer: 3,
  cancel: 4,
  reject: 5,
  adjust: 6,
} as const;

export const SCHEDULER_REASON = {
  none: 0,
  invalidDescriptor: 1,
  deadlineExpired: 2,
  deadlineInfeasible: 3,
  estimateUnknown: 4,
  queueFull: 5,
  classCap: 6,
  oversize: 7,
  budgetExhausted: 8,
  resourceUnavailable: 9,
  cancelledRequest: 10,
  policyRejected: 11,
  shuttingDown: 12,
} as const;

export const TASK_STATE = {
  queued: 1,
  running: 2,
  completed: 3,
  failed: 4,
  cancelled: 5,
} as const;

export interface SchedulerConfig {
  readonly workerCount?: number;
  readonly queueCapacityBackground?: number;
  readonly queueCapacityInteractive?: number;
  readonly queueCapacitySystem?: number;
  readonly agingIntervalNs?: number;
  readonly agingBoostPerInterval?: number;
  readonly estimateConfidenceMin?: number;
}

export interface SchedulerOptions extends SchedulerConfig {
  readonly sessionManager?: EdgeFlowSessionManager;
}

export interface SchedulerDecision {
  readonly outcome: number;
  readonly reason: number;
  readonly taskId: number;
  readonly sequence: number;
  readonly enqueueNs: number;
  readonly effectivePriority: number;
  readonly detail: string;
}

export interface SchedulerStats {
  readonly policyVersion: number;
  readonly workerCount: number;
  readonly queuedBackground: number;
  readonly queuedInteractive: number;
  readonly queuedSystem: number;
  readonly queuedTotal: number;
  readonly running: number;
  readonly maxRunningObserved: number;
  readonly admittedTotal: number;
  readonly queuedOutcomeTotal: number;
  readonly completedTotal: number;
  readonly failedTotal: number;
  readonly cancelledTotal: number;
  readonly expiredRemovedTotal: number;
  readonly rejectedTotal: number;
  readonly queueFullRejects: number;
  readonly deadlineRejects: number;
  readonly budgetRejects: number;
  readonly oversizeRejects: number;
  readonly estimateRejects: number;
  readonly invalidRejects: number;
  readonly cancelRequestsTotal: number;
  readonly cancelUnsupportedInflightTotal: number;
  readonly maxQueueWaitNs: number;
  readonly maxServiceNs: number;
  readonly totalQueueWaitNs: number;
  readonly totalServiceNs: number;
}

export interface TaskStatus {
  readonly requestId: string;
  readonly taskClass: number;
  readonly priority: number;
  readonly effectivePriorityAtDispatch: number;
  readonly state: number;
  readonly resultStatus: number;
  readonly taskId: number;
  readonly sequence: number;
  readonly enqueueNs: number;
  readonly startNs: number;
  readonly finishNs: number;
  readonly queueWaitNs: number;
  readonly serviceNs: number;
  readonly cancelRequested: boolean;
  readonly reason: string;
}

export interface TaskSubmitDescriptor {
  readonly requestId?: string;
  readonly taskClass: number;
  readonly priority?: number;
  readonly deadlineOffsetNs?: number;
  readonly serviceEstimateNs?: number;
  readonly estimateConfidence?: number;
  readonly resourceBytes?: number;
  readonly policyMode?: "strict" | "best-effort" | number;
  /** Optional M4 session to execute on the worker (input is required with a session). */
  readonly session?: EdgeFlowSession;
  readonly input?: Float32TensorInput;
  readonly flags?: number;
}

export interface TaskSubmitResult {
  readonly accepted: boolean;
  readonly decision: SchedulerDecision;
  readonly task: EdgeFlowSchedulerTask | null;
  readonly status?: number;
}

export interface WaitResult {
  readonly timedOut: boolean;
  readonly status: TaskStatus;
}

/** Closeable owner of one M5 scheduled task token. */
export class EdgeFlowSchedulerTask {
  private handleValue: number | null;
  private readonly native: NativeEdgeFlowRuntimeModule;
  readonly taskId: number;

  constructor(native: NativeEdgeFlowRuntimeModule, handle: number, taskId: number) {
    this.native = native;
    this.handleValue = handle;
    this.taskId = taskId;
    this.handle = this.handle.bind(this);
  }

  private handle(): number {
    if (this.handleValue === null) throw closedHandleError("scheduler task");
    return this.handleValue;
  }

  get isClosed(): boolean {
    return this.handleValue === null;
  }

  async status(): Promise<TaskStatus> {
    return JSON.parse(await this.native.schedulerTaskStatus(this.handle())) as TaskStatus;
  }

  /** Waits up to timeoutMs for a terminal state; resolves with timedOut + last status. */
  async wait(timeoutMs = 1000): Promise<WaitResult> {
    const result = JSON.parse(
      await this.native.schedulerTaskWait(this.handle(), Math.max(0, timeoutMs) * 1_000_000),
    ) as WaitResult;
    return result;
  }

  async cancel(): Promise<void> {
    await this.native.schedulerCancel(this.handle());
  }

  /** Takes the completed task's owned output once; null when there is no output. */
  async takeOutput(): Promise<Float32TensorOutput | null> {
    const result = await this.native.schedulerTaskTakeOutput(this.handle());
    if (result === null) return null;
    return decodeFloat32TensorWire(result);
  }

  /** Releases the caller's task token exactly once (running work finishes safely). */
  async release(): Promise<void> {
    const current = this.handleValue;
    if (current === null) return;
    this.handleValue = null;
    await this.native.schedulerTaskRelease(current);
  }
}

/** Closeable owner of the single global M5 scheduler. */
export class EdgeFlowScheduler {
  private handleValue: number | null;
  private readonly native: NativeEdgeFlowRuntimeModule;

  constructor(native: NativeEdgeFlowRuntimeModule, handle: number) {
    this.native = native;
    this.handleValue = handle;
  }

  get isClosed(): boolean {
    return this.handleValue === null;
  }

  /** Opaque scheduler token for M6 pipeline run options. */
  get handle(): number {
    if (this.handleValue === null) throw closedHandleError("scheduler");
    return this.handleValue;
  }

  async submit(descriptor: TaskSubmitDescriptor): Promise<TaskSubmitResult> {
    const payload: Record<string, unknown> = {
      requestId: descriptor.requestId ?? "",
      taskClass: descriptor.taskClass,
      priority: descriptor.priority ?? 0,
      deadlineOffsetNs: descriptor.deadlineOffsetNs ?? 0,
      serviceEstimateNs: descriptor.serviceEstimateNs ?? 0,
      estimateConfidence: descriptor.estimateConfidence ?? 0,
      resourceBytes: descriptor.resourceBytes ?? 0,
      policyMode: descriptor.policyMode ?? "best-effort",
      flags: descriptor.flags ?? 0,
    };
    if (descriptor.session) {
      if (!descriptor.input) throw new Error("scheduler submit: input is required when a session is given");
      payload.session = descriptor.session.handle;
      payload.input = JSON.parse(encodeFloat32TensorWire(descriptor.input));
    }
    const result = JSON.parse(
      await this.native.schedulerSubmit(this.handle, JSON.stringify(payload)),
    ) as { accepted: boolean; task: number; status?: number; decision: SchedulerDecision };
    const task = result.accepted && result.task !== 0
      ? new EdgeFlowSchedulerTask(this.native, result.task, result.decision.taskId)
      : null;
    return {
      accepted: result.accepted,
      decision: result.decision,
      task,
      status: result.status,
    };
  }

  async stats(): Promise<SchedulerStats> {
    return JSON.parse(await this.native.schedulerGetStats(this.handle)) as SchedulerStats;
  }

  /** Stops workers, cancels queued work and releases the scheduler handle once. */
  async close(): Promise<void> {
    const current = this.handleValue;
    if (current === null) return;
    this.handleValue = null;
    await this.native.schedulerDestroy(current);
  }
}

export async function openScheduler(
  options: SchedulerOptions = {},
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<EdgeFlowScheduler> {
  const module = requireRuntimeNativeModule(native);
  const payload = {
    sessionManager: options.sessionManager ? options.sessionManager.handle : null,
    workerCount: options.workerCount ?? 1,
    queueCapacityBackground: options.queueCapacityBackground ?? 8,
    queueCapacityInteractive: options.queueCapacityInteractive ?? 8,
    queueCapacitySystem: options.queueCapacitySystem ?? 4,
    agingIntervalNs: options.agingIntervalNs ?? 1_000_000_000,
    agingBoostPerInterval: options.agingBoostPerInterval ?? 1,
    estimateConfidenceMin: options.estimateConfidenceMin ?? 50,
    policyVersion: 1,
  };
  const handle = await module.schedulerCreate(JSON.stringify(payload));
  if (handle === 0) {
    throw new EdgeFlowError(EdgeFlowStatus.internalError, "internal_error", "scheduler create returned no handle");
  }
  return new EdgeFlowScheduler(module, handle);
}

// Re-exported so callers of this module also pull the error type they can catch.
export { EdgeFlowError };
export type { Float32TensorOutput, NativeEdgeFlowRuntimeModule, SessionManagerOptions };
export function getSchedulerNativeModule(): NativeEdgeFlowRuntimeModule | null {
  return getRuntimeNativeModule();
}