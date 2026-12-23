// Host tests for the M6 pipeline DAG facade (EdgeFlowRuntime native module).
import test from "node:test";
import assert from "node:assert/strict";
import {
  EdgeFlowError,
  EdgeFlowStatus,
  PIPELINE_DIAGNOSTIC_CODE,
  PIPELINE_FAILURE_POLICY,
  PIPELINE_NODE_KIND,
  PIPELINE_RUN_STATUS,
  compilePipeline,
} from "../src/index";
import type {
  EdgeFlowScheduler,
  EdgeFlowSession,
  NativeEdgeFlowRuntimeModule,
  PipelineCompileInputs,
  PipelineDescriptor,
} from "../src/index";

const DESCRIPTOR: PipelineDescriptor = {
  pipelineId: "lens.coach.pipeline",
  pipelineVersion: 1,
  failurePolicy: "fail_fast",
  nodes: [
    {
      nodeId: 1,
      name: "facemesh",
      kind: "model",
      taskClass: 2,
      priority: 4,
      resourceEstimateBytes: 2470068,
      modelId: "org.edgeflow.facemesh",
      modelVersion: 1,
      variant: "fp32",
      manifestDigest: "1a7cfb4b10b455c026b31876a0e39b5599d0345f2953504b47a8ddf9cc01889e",
      ports: [
        { portId: "in", direction: 1, dtype: "float32", dims: [1, 3, 192, 192] },
        { portId: "out", direction: 2, dtype: "float32", dims: [1, 1405] },
      ],
    },
  ],
  edges: [],
  outputs: [{ nodeId: 1, portId: "out" }],
};

const INPUTS: PipelineCompileInputs = {
  modelFacts: [
    {
      modelId: "org.edgeflow.facemesh",
      modelVersion: 1,
      variant: "fp32",
      manifestDigest: DESCRIPTOR.nodes[0].manifestDigest!,
      runtimeId: "executorch",
      runtimeVersion: "1.5.0",
      runtimeBuildId: "test",
      capabilitySnapshotKey: "4fd20e82",
      trusted: true,
      compatible: true,
    },
  ],
  resourceLimitBytes: 64 * 1024 * 1024,
};

function makeFake() {
  const calls: Array<{ method: string; args: unknown[] }> = [];
  const destroyed: number[] = [];
  let compileOk = true;
  const record = (method: string, args: unknown[]) => calls.push({ method, args });
  const out = Buffer.from(new Float32Array([9.5, 1.5]).buffer);
  const raw = {
    pipelineCompile: async (descriptorJson: string, inputsJson: string) => {
      record("pipelineCompile", [descriptorJson, inputsJson]);
      if (!compileOk) {
        return JSON.stringify({
          ok: false,
          plan: 0,
          digest: "",
          status: 2,
          diagnostic: { status: 2, code: 8, nodeId: 0, message: "cycle detected", cycleWitness: "2->1->2" },
        });
      }
      return JSON.stringify({
        ok: true,
        plan: 801,
        digest: "aa".repeat(32),
        status: 0,
        diagnostic: { status: 0, code: 0, nodeId: 0, message: "", cycleWitness: "" },
      });
    },
    pipelinePlanDigest: async (plan: number) => {
      record("pipelinePlanDigest", [plan]);
      return "aa".repeat(32);
    },
    pipelinePlanDestroy: async (plan: number) => {
      record("pipelinePlanDestroy", [plan]);
      destroyed.push(plan);
    },
    pipelineRun: async (plan: number, optionsJson: string) => {
      record("pipelineRun", [plan, optionsJson]);
      return JSON.stringify({
        status: 0,
        runStatus: PIPELINE_RUN_STATUS.completed,
        resultStatus: 0,
        planDigest: "aa".repeat(32),
        reason: "",
        nodeStatuses: [
          {
            nodeId: 1,
            state: 1,
            resultStatus: 0,
            reason: "",
            queueWaitNs: 100,
            serviceNs: 5000,
            submitOrder: 0,
            completionOrder: 0,
          },
        ],
        outputs: [{ dataBase64: out.toString("base64"), byteLength: out.length }],
      });
    },
  };
  return {
    native: raw as unknown as NativeEdgeFlowRuntimeModule,
    calls,
    destroyed,
    setCompileOk: (ok: boolean) => {
      compileOk = ok;
    },
  };
}

test("M6 compile: forwards descriptor + facts JSON, returns plan and digest", async () => {
  const f = makeFake();
  const result = await compilePipeline(DESCRIPTOR, INPUTS, f.native);
  assert.equal(result.ok, true);
  assert.ok(result.plan);
  assert.equal(result.digest, "aa".repeat(32));
  assert.equal(result.plan.digest, "aa".repeat(32));
  const [descriptorJson, inputsJson] = f.calls[0].args as [string, string];
  const wire = JSON.parse(descriptorJson) as { pipelineId: string; nodes: Array<{ kind: string; ports: unknown[] }> };
  assert.equal(wire.pipelineId, "lens.coach.pipeline");
  assert.equal(wire.nodes[0].kind, "model");
  assert.equal(wire.nodes[0].ports.length, 2);
  const wireInputs = JSON.parse(inputsJson) as {
    modelFacts: Array<{ trusted: boolean; stale: boolean }>;
    resourceLimitBytes: number;
  };
  assert.equal(wireInputs.modelFacts[0].trusted, true);
  assert.equal(wireInputs.modelFacts[0].stale, false);
  assert.equal(wireInputs.resourceLimitBytes, 64 * 1024 * 1024);
  assert.equal(await result.plan!.planDigest(), "aa".repeat(32));
  await result.plan!.close();
  await result.plan!.close();
  assert.deepEqual(f.destroyed, [801]);
  await assert.rejects(
    () => result.plan!.planDigest(),
    (error: unknown) => error instanceof EdgeFlowError && error.status === EdgeFlowStatus.invalidHandle,
  );
});

test("M6 compile failure returns diagnostic + cycle witness and no plan", async () => {
  const f = makeFake();
  f.setCompileOk(false);
  const result = await compilePipeline(DESCRIPTOR, INPUTS, f.native);
  assert.equal(result.ok, false);
  assert.equal(result.plan, null);
  assert.equal(result.status, 2);
  assert.equal(result.diagnostic.code, PIPELINE_DIAGNOSTIC_CODE.cycle);
  assert.equal(result.diagnostic.cycleWitness, "2->1->2");
});

test("M6 run: sends scheduler/session/input bindings and decodes outputs", async () => {
  const f = makeFake();
  const compiled = await compilePipeline(DESCRIPTOR, INPUTS, f.native);
  const scheduler = { handle: 601 } as unknown as EdgeFlowScheduler;
  const session = { handle: 401 } as unknown as EdgeFlowSession;
  const run = await compiled.plan!.run({
    scheduler,
    inputs: [{ nodeId: 1, portId: "in", dims: [2], data: new Float32Array([1, 2]) }],
    sessions: [
      {
        modelId: "org.edgeflow.facemesh",
        modelVersion: 1,
        variant: "fp32",
        manifestDigest: DESCRIPTOR.nodes[0].manifestDigest!,
        session,
      },
    ],
    maxInflightNodes: 2,
  });
  assert.equal(run.ok, true);
  assert.equal(run.runStatus, PIPELINE_RUN_STATUS.completed);
  assert.equal(run.nodeStatuses[0].nodeId, 1);
  assert.ok(Math.abs(run.outputs[0].data[0] - 9.5) < 1e-6);
  assert.equal(run.outputs[0].byteLength, 8);
  const [planArg, optionsArg] = f.calls.find((c) => c.method === "pipelineRun")!.args as [number, string];
  assert.equal(planArg, 801);
  const options = JSON.parse(optionsArg) as {
    scheduler: number;
    maxInflightNodes: number;
    nodeStatusCapacity: number;
    outputCapacity: number;
    inputs: Array<{ dataBase64: string; dims: number[] }>;
    sessions: Array<{ session: number }>;
  };
  assert.equal(options.scheduler, 601);
  assert.equal(options.maxInflightNodes, 2);
  assert.equal(options.nodeStatusCapacity, 1);
  assert.equal(options.outputCapacity, 1);
  assert.equal(options.sessions[0].session, 401);
  assert.deepEqual(Array.from(Buffer.from(options.inputs[0].dataBase64, "base64")), Array.from(Buffer.from(new Float32Array([1, 2]).buffer)));
  await compiled.plan!.close();
});

test("M6 constants mirror the C enums", () => {
  assert.equal(PIPELINE_NODE_KIND.model, 1);
  assert.equal(PIPELINE_NODE_KIND.op, 2);
  assert.equal(PIPELINE_NODE_KIND.aggregate, 3);
  assert.equal(PIPELINE_FAILURE_POLICY.failFast, 1);
  assert.equal(PIPELINE_FAILURE_POLICY.allowIndependent, 2);
  assert.equal(PIPELINE_FAILURE_POLICY.tolerate, 3);
  assert.equal(PIPELINE_DIAGNOSTIC_CODE.cycle, 8);
  assert.equal(PIPELINE_DIAGNOSTIC_CODE.modelNotTrusted, 15);
});
