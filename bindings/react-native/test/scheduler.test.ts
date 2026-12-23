// Host tests for the M5 scheduler facade (EdgeFlowRuntime native module).
import test from "node:test";
import assert from "node:assert/strict";
import {
  EdgeFlowError,
  EdgeFlowStatus,
  SCHEDULER_REASON,
  TASK_CLASS,
  TASK_STATE,
  openScheduler,
  wrapEdgeFlowRuntimeNative,
} from "../src/index";
import type {
  EdgeFlowSession,
  NativeEdgeFlowRuntimeModule,
  SchedulerDecision,
  SchedulerStats,
  TaskStatus,
} from "../src/index";

const DECISION_ADMIT: SchedulerDecision = {
  outcome: 2,
  reason: 0,
  taskId: 7,
  sequence: 1,
  enqueueNs: 123456789,
  effectivePriority: 16,
  detail: "",
};

const TASK_STATUS: TaskStatus = {
  requestId: "req-1",
  taskClass: TASK_CLASS.interactive,
  priority: 0,
  effectivePriorityAtDispatch: 16,
  state: TASK_STATE.completed,
  resultStatus: 0,
  taskId: 7,
  sequence: 1,
  enqueueNs: 123456789,
  startNs: 123500000,
  finishNs: 124000000,
  queueWaitNs: 43211,
  serviceNs: 500000,
  cancelRequested: false,
  reason: "",
};

const STATS: SchedulerStats = {
  policyVersion: 1,
  workerCount: 1,
  queuedBackground: 0,
  queuedInteractive: 0,
  queuedSystem: 0,
  queuedTotal: 0,
  running: 0,
  maxRunningObserved: 1,
  admittedTotal: 1,
  queuedOutcomeTotal: 0,
  completedTotal: 1,
  failedTotal: 0,
  cancelledTotal: 0,
  expiredRemovedTotal: 0,
  rejectedTotal: 0,
  queueFullRejects: 0,
  deadlineRejects: 0,
  budgetRejects: 0,
  oversizeRejects: 0,
  estimateRejects: 0,
  invalidRejects: 0,
  cancelRequestsTotal: 0,
  cancelUnsupportedInflightTotal: 0,
  maxQueueWaitNs: 43211,
  maxServiceNs: 500000,
  totalQueueWaitNs: 43211,
  totalServiceNs: 500000,
};

function makeFake() {
  const calls: Array<{ method: string; args: unknown[] }> = [];
  const destroyed: number[] = [];
  const released: number[] = [];
  let submitMode: "accept" | "reject" = "accept";
  const record = (method: string, args: unknown[]) => calls.push({ method, args });
  const fake = {
    schedulerCreate: async (configJson: string) => {
      record("schedulerCreate", [configJson]);
      return 601;
    },
    schedulerDestroy: async (handle: number) => {
      record("schedulerDestroy", [handle]);
      destroyed.push(handle);
    },
    schedulerSubmit: async (scheduler: number, descriptorJson: string) => {
      record("schedulerSubmit", [scheduler, descriptorJson]);
      if (submitMode === "reject") {
        return JSON.stringify({
          accepted: false,
          task: 0,
          status: EdgeFlowStatus.quota,
          decision: { ...DECISION_ADMIT, outcome: 5, reason: SCHEDULER_REASON.queueFull, taskId: 0, detail: "queue full" },
        });
      }
      return JSON.stringify({ accepted: true, task: 701, decision: DECISION_ADMIT });
    },
    schedulerCancel: async (task: number) => {
      record("schedulerCancel", [task]);
    },
    schedulerTaskWait: async (task: number, timeoutNs: number) => {
      record("schedulerTaskWait", [task, timeoutNs]);
      return JSON.stringify({ timedOut: false, status: TASK_STATUS });
    },
    schedulerTaskStatus: async (task: number) => {
      record("schedulerTaskStatus", [task]);
      return JSON.stringify(TASK_STATUS);
    },
    schedulerTaskTakeOutput: async (task: number) => {
      record("schedulerTaskTakeOutput", [task]);
      const out = Buffer.from(new Float32Array([9.5]).buffer);
      return JSON.stringify({ dataBase64: out.toString("base64"), byteLength: out.length });
    },
    schedulerTaskRelease: async (task: number) => {
      record("schedulerTaskRelease", [task]);
      released.push(task);
    },
    schedulerGetStats: async (scheduler: number) => {
      record("schedulerGetStats", [scheduler]);
      return JSON.stringify(STATS);
    },
  };
  return {
    native: fake as unknown as NativeEdgeFlowRuntimeModule,
    raw: fake as unknown as Record<string, any>,
    calls,
    destroyed,
    released,
    setSubmitMode: (mode: "accept" | "reject") => {
      submitMode = mode;
    },
  };
}

test("M5 scheduler: create config, submit no-op task, wait, take output, stats and close", async () => {
  const f = makeFake();
  const scheduler = await openScheduler({ workerCount: 2, queueCapacityInteractive: 16 }, f.native);
  const config = JSON.parse(f.calls[0].args[0] as string) as Record<string, unknown>;
  assert.equal(config.workerCount, 2);
  assert.equal(config.queueCapacityInteractive, 16);
  assert.equal(config.sessionManager, null);
  assert.equal(config.policyVersion, 1);

  const submit = await scheduler.submit({
    requestId: "req-1",
    taskClass: TASK_CLASS.interactive,
    priority: 0,
    serviceEstimateNs: 500000,
    estimateConfidence: 80,
  });
  assert.equal(submit.accepted, true);
  assert.ok(submit.task);
  assert.equal(submit.task.taskId, 7);
  assert.equal(submit.decision.effectivePriority, 16);
  const desc = JSON.parse(f.calls.find((c) => c.method === "schedulerSubmit")!.args[1] as string) as Record<string, unknown>;
  assert.equal(desc.requestId, "req-1");
  assert.equal(desc.taskClass, 2);
  assert.equal(desc.policyMode, "best-effort");

  const waited = await submit.task!.wait(50);
  assert.equal(waited.timedOut, false);
  assert.equal(waited.status.state, TASK_STATE.completed);
  const waitCall = f.calls.find((c) => c.method === "schedulerTaskWait")!;
  assert.equal(waitCall.args[1], 50_000_000);

  const output = await submit.task!.takeOutput();
  assert.ok(output);
  assert.ok(Math.abs(output.data[0] - 9.5) < 1e-6);
  await submit.task!.cancel();
  await submit.task!.release();
  await submit.task!.release();
  assert.deepEqual(f.released, [701]);

  const stats = await scheduler.stats();
  assert.equal(stats.completedTotal, 1);
  assert.equal(stats.maxServiceNs, 500000);
  await scheduler.close();
  await scheduler.close();
  assert.deepEqual(f.destroyed, [601]);
});

test("M5 scheduler: rejected admission resolves accepted=false with stable reason and no task", async () => {
  const f = makeFake();
  f.setSubmitMode("reject");
  const scheduler = await openScheduler({}, f.native);
  const submit = await scheduler.submit({ taskClass: TASK_CLASS.background });
  assert.equal(submit.accepted, false);
  assert.equal(submit.task, null);
  assert.equal(submit.status, EdgeFlowStatus.quota);
  assert.equal(submit.decision.reason, SCHEDULER_REASON.queueFull);
  assert.equal(submit.decision.detail, "queue full");
  await scheduler.close();
});

test("M5 scheduler: submits a session-backed task with encoded input tensor", async () => {
  const f = makeFake();
  const scheduler = await openScheduler({}, f.native);
  const session = { handle: 401 } as unknown as EdgeFlowSession;
  const submit = await scheduler.submit({
    taskClass: TASK_CLASS.interactive,
    serviceEstimateNs: 1_000_000,
    estimateConfidence: 90,
    session,
    input: { dims: [2], data: new Float32Array([1, 2]) },
  });
  assert.equal(submit.accepted, true);
  const desc = JSON.parse(f.calls.find((c) => c.method === "schedulerSubmit")!.args[1] as string) as {
    session: number;
    input: { dtype: string; dims: number[]; dataBase64: string };
  };
  assert.equal(desc.session, 401);
  assert.equal(desc.input.dtype, "float32");
  assert.deepEqual(desc.input.dims, [2]);
  assert.deepEqual(Array.from(Buffer.from(desc.input.dataBase64, "base64")), Array.from(Buffer.from(new Float32Array([1, 2]).buffer)));

  await assert.rejects(
    async () => scheduler.submit({ taskClass: TASK_CLASS.interactive, session }),
    /input is required/,
  );
  await scheduler.close();
});

test("M5 closed scheduler rejects locally and missing native module reports notSupported", async () => {
  const f = makeFake();
  const scheduler = await openScheduler({}, f.native);
  await scheduler.close();
  await assert.rejects(
    () => scheduler.stats(),
    (error: unknown) => error instanceof EdgeFlowError && error.status === EdgeFlowStatus.invalidHandle,
  );
  await assert.rejects(
    () => openScheduler({}, null),
    (error: unknown) => error instanceof EdgeFlowError && error.status === EdgeFlowStatus.notSupported,
  );
});

test("M5 native rejections are mapped through the wrapper", async () => {
  const raw = {
    schedulerCreate: async () => {
      throw { code: 12, message: "scheduler instance already exists" };
    },
  };
  const native = wrapEdgeFlowRuntimeNative(raw as unknown as Record<string, any>);
  await assert.rejects(
    () => openScheduler({}, native),
    (error: unknown) =>
      error instanceof EdgeFlowError && error.status === 12 && error.statusName === "conflict" && error.message === "scheduler instance already exists",
  );
});
