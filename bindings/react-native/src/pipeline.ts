// M6 model-call DAG over the frozen C ABI (additive v1; ABI version unchanged).
//
// Compilation validates a bounded typed graph against pinned M1/M2/M3 model facts
// and emits an immutable plan with a deterministic digest. Execution runs
// synchronously on the caller thread and submits every node to the one provided
// M5 scheduler; M6 owns no threads. Compile problems are returned (not thrown) as
// a diagnostic with the core's stable code / cycle witness, and run outcomes are
// returned in `runStatus`/`nodeStatuses` while the promise still resolves.
import { EdgeFlowError, EdgeFlowStatus } from "./types";
import {
  closedHandleError,
  decodeFloat32TensorWire,
  encodeFloat32TensorWire,
  requireRuntimeNativeModule,
} from "./sessions";
import type {
  EdgeFlowSession,
  Float32TensorOutput,
  NativeEdgeFlowRuntimeModule,
} from "./sessions";
import type { EdgeFlowScheduler } from "./scheduler";
import type { RuntimeCapabilities } from "./model";

export const PIPELINE_NODE_KIND = { model: 1, op: 2, aggregate: 3 } as const;
export const PIPELINE_FAILURE_POLICY = {
  inherit: 0,
  failFast: 1,
  allowIndependent: 2,
  tolerate: 3,
} as const;
export const PIPELINE_AGGREGATION_POLICY = { none: 0, requireAll: 1, allowSkipped: 2 } as const;
export const PIPELINE_EDGE_KIND = { data: 1, condition: 2 } as const;
export const PIPELINE_CONDITION = { always: 0, true: 1, false: 2 } as const;
export const PIPELINE_NODE_STATE = { succeeded: 1, failed: 2, cancelled: 3, skipped: 4 } as const;
export const PIPELINE_RUN_STATUS = {
  completed: 1,
  partialSuccess: 2,
  failed: 3,
  cancelled: 4,
  deadlineExceeded: 5,
  skipped: 6,
} as const;
export const PIPELINE_DIAGNOSTIC_CODE = {
  ok: 0,
  unknownSchema: 1,
  invalidDescriptor: 2,
  oversizedGraph: 3,
  duplicateNode: 4,
  duplicatePort: 5,
  missingReference: 6,
  duplicateEdge: 7,
  cycle: 8,
  typeMismatch: 9,
  shapeMismatch: 10,
  unsupportedNodeKind: 11,
  unsupportedOperation: 12,
  invalidCondition: 13,
  modelPinInvalid: 14,
  modelNotTrusted: 15,
  modelIncompatible: 16,
  modelStale: 17,
  resourceOverBound: 18,
  outputInvalid: 19,
  unreachableNode: 20,
  inputBinding: 21,
  sessionBinding: 22,
  internal: 23,
} as const;

export interface PipelinePort {
  readonly portId: string;
  readonly direction: 1 | 2;
  readonly dtype: string;
  readonly dims: number[];
}

export interface PipelineNode {
  readonly nodeId: number;
  readonly name?: string;
  readonly kind: "model" | "op" | "aggregate" | number;
  readonly failurePolicy?: "inherit" | "fail_fast" | "allow_independent" | "tolerate" | number;
  readonly aggregationPolicy?: number;
  readonly taskClass?: number;
  readonly priority?: number;
  readonly deadlineOffsetNs?: number;
  readonly resourceEstimateBytes?: number;
  readonly modelId?: string;
  readonly modelVersion?: number;
  readonly variant?: string;
  readonly manifestDigest?: string;
  readonly opName?: string;
  readonly params?: number[];
  readonly ports: PipelinePort[];
}

export interface PipelineEdge {
  readonly fromNode: number;
  readonly fromPort: string;
  readonly toNode: number;
  readonly toPort: string;
  readonly kind?: "data" | "condition" | number;
  readonly condition?: "always" | "true" | "false" | number;
}

export interface PipelineGraphOutput {
  readonly nodeId: number;
  readonly portId: string;
}

export interface PipelineDescriptor {
  readonly pipelineId: string;
  readonly pipelineVersion?: number;
  readonly schemaVersion?: number;
  readonly failurePolicy?: "fail_fast" | "allow_independent" | "tolerate" | "inherit" | number;
  readonly nodes: PipelineNode[];
  readonly edges: PipelineEdge[];
  readonly outputs: PipelineGraphOutput[];
  readonly metadataBase64?: string;
}

export interface PipelineModelFact {
  readonly modelId: string;
  readonly modelVersion: number;
  readonly variant: string;
  readonly manifestDigest: string;
  readonly runtimeId: string;
  readonly runtimeVersion: string;
  readonly runtimeBuildId: string;
  readonly capabilitySnapshotKey: string;
  readonly trusted: boolean;
  readonly compatible: boolean;
  readonly stale?: boolean;
}

export interface PipelineCompileInputs {
  readonly capabilities?: RuntimeCapabilities;
  readonly modelFacts: PipelineModelFact[];
  readonly resourceLimitBytes: number;
}

export interface PipelineDiagnostic {
  readonly status: number;
  readonly code: number;
  readonly nodeId: number;
  readonly message: string;
  readonly cycleWitness: string;
}

export interface PipelineCompileResult {
  readonly ok: boolean;
  readonly plan: EdgeFlowPipelinePlan | null;
  readonly digest: string;
  readonly status: number;
  readonly diagnostic: PipelineDiagnostic;
}

export interface PipelineNodeStatus {
  readonly nodeId: number;
  readonly state: number;
  readonly resultStatus: number;
  readonly reason: string;
  readonly queueWaitNs: number;
  readonly serviceNs: number;
  readonly submitOrder: number;
  readonly completionOrder: number;
}

export interface PipelineRunResult {
  readonly status: number;
  readonly ok: boolean;
  readonly runStatus: number;
  readonly resultStatus: number;
  readonly planDigest: string;
  readonly reason: string;
  readonly nodeStatuses: PipelineNodeStatus[];
  readonly outputs: Float32TensorOutput[];
}

export interface PipelineRunInputBinding {
  readonly nodeId: number;
  readonly portId: string;
  readonly dims: number[];
  readonly data: Float32Array;
}

export interface PipelineRunSessionBinding {
  readonly modelId: string;
  readonly modelVersion: number;
  readonly variant: string;
  readonly manifestDigest: string;
  readonly session: EdgeFlowSession;
}

export interface PipelineRunOptions {
  readonly scheduler: EdgeFlowScheduler;
  readonly inputs?: PipelineRunInputBinding[];
  readonly sessions?: PipelineRunSessionBinding[];
  readonly deadlineOffsetNs?: number;
  readonly maxInflightNodes?: number;
  readonly maxLiveIntermediateBytes?: number;
  readonly maxLiveValues?: number;
}

const SUCCESS_RUN_STATUSES = new Set<number>([
  PIPELINE_RUN_STATUS.completed,
  PIPELINE_RUN_STATUS.partialSuccess,
  PIPELINE_RUN_STATUS.skipped,
]);

/** Closeable owner of an immutable compiled M6 plan. */
export class EdgeFlowPipelinePlan {
  private handleValue: number | null;
  private readonly native: NativeEdgeFlowRuntimeModule;
  readonly digest: string;
  private readonly nodeCount: number;
  private readonly outputCount: number;

  constructor(native: NativeEdgeFlowRuntimeModule, handle: number, digest: string, nodeCount: number, outputCount: number) {
    this.native = native;
    this.handleValue = handle;
    this.digest = digest;
    this.nodeCount = nodeCount;
    this.outputCount = outputCount;
  }

  get isClosed(): boolean {
    return this.handleValue === null;
  }

  /** Opaque plan token for M10 stream processor configuration. */
  get handle(): number {
    if (this.handleValue === null) throw closedHandleError("pipeline plan");
    return this.handleValue;
  }

  private handleToken(): number {
    return this.handle;
  }

  async planDigest(): Promise<string> {
    return this.native.pipelinePlanDigest(this.handleToken());
  }

  async run(options: PipelineRunOptions): Promise<PipelineRunResult> {
    const inputs = (options.inputs ?? []).map((binding) => {
      const wire = JSON.parse(
        encodeFloat32TensorWire({ dims: binding.dims, data: binding.data }),
      ) as { dtype: string; dims: number[]; dataBase64: string };
      return {
        nodeId: binding.nodeId,
        portId: binding.portId,
        dtype: wire.dtype,
        dims: wire.dims,
        dataBase64: wire.dataBase64,
      };
    });
    const sessions = (options.sessions ?? []).map((binding) => ({
      modelId: binding.modelId,
      modelVersion: binding.modelVersion,
      variant: binding.variant,
      manifestDigest: binding.manifestDigest,
      session: binding.session.handle,
    }));
    const payload = {
      scheduler: options.scheduler.handle,
      inputs,
      sessions,
      deadlineOffsetNs: options.deadlineOffsetNs ?? 0,
      maxInflightNodes: options.maxInflightNodes ?? 0,
      maxLiveIntermediateBytes: options.maxLiveIntermediateBytes ?? 0,
      maxLiveValues: options.maxLiveValues ?? 0,
      nodeStatusCapacity: Math.max(this.nodeCount, 1),
      outputCapacity: Math.max(this.outputCount, 1),
    };
    const raw = JSON.parse(await this.native.pipelineRun(this.handleToken(), JSON.stringify(payload))) as {
      status: number;
      runStatus: number;
      resultStatus: number;
      planDigest: string;
      reason: string;
      nodeStatuses: PipelineNodeStatus[];
      outputs: Array<{ dataBase64: string; byteLength: number }>;
    };
    return {
      status: raw.status,
      ok: SUCCESS_RUN_STATUSES.has(raw.runStatus),
      runStatus: raw.runStatus,
      resultStatus: raw.resultStatus,
      planDigest: raw.planDigest,
      reason: raw.reason,
      nodeStatuses: raw.nodeStatuses,
      outputs: raw.outputs.map((item) => decodeFloat32TensorWire(JSON.stringify(item))),
    };
  }

  /** Releases the immutable plan handle exactly once. */
  async close(): Promise<void> {
    const current = this.handleValue;
    if (current === null) return;
    this.handleValue = null;
    await this.native.pipelinePlanDestroy(current);
  }
}

export async function compilePipeline(
  descriptor: PipelineDescriptor,
  inputs: PipelineCompileInputs,
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<PipelineCompileResult> {
  const module = requireRuntimeNativeModule(native);
  const descriptorWire = {
    pipelineId: descriptor.pipelineId,
    pipelineVersion: descriptor.pipelineVersion ?? 1,
    schemaVersion: descriptor.schemaVersion ?? 1,
    failurePolicy: descriptor.failurePolicy ?? "fail_fast",
    nodes: descriptor.nodes,
    edges: descriptor.edges,
    outputs: descriptor.outputs,
    metadataBase64: descriptor.metadataBase64,
  };
  const inputsWire = {
    capabilities: inputs.capabilities,
    modelFacts: inputs.modelFacts.map((fact) => ({ stale: false, ...fact })),
    resourceLimitBytes: inputs.resourceLimitBytes,
  };
  const raw = JSON.parse(
    await module.pipelineCompile(JSON.stringify(descriptorWire), JSON.stringify(inputsWire)),
  ) as {
    ok: boolean;
    plan: number;
    digest: string;
    status: number;
    diagnostic: PipelineDiagnostic;
  };
  const plan = raw.ok && raw.plan !== 0
    ? new EdgeFlowPipelinePlan(
        module,
        raw.plan,
        raw.digest,
        Math.max(descriptor.nodes.length, 1),
        Math.max(descriptor.outputs.length, 1),
      )
    : null;
  return {
    ok: raw.ok,
    plan,
    digest: raw.digest,
    status: raw.status,
    diagnostic: raw.diagnostic,
  };
}

export { EdgeFlowError, EdgeFlowStatus };