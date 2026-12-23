// M10 generic bounded stream over the frozen C ABI (additive v1; ABI unchanged).
//
// Modality-neutral packets with clock/GAP/EOS metadata, bounded per-edge rings
// (latest-only / preserve-all-reject-new / block-if-allowed), EdgeFlow-owned
// payload tokens released exactly once, source lifecycle commands/events and a
// bounded processor that drives an M6 plan through the M5 scheduler. Results of
// these calls carry the core's structured error {status, code, field, message};
// only transport/native failures reject.
import { EdgeFlowError, EdgeFlowStatus } from "./types";
import {
  closedHandleError,
  decodeFloat32TensorWire,
  encodeFloat32TensorWire,
  requireRuntimeNativeModule,
} from "./sessions";
import type { Float32TensorOutput, NativeEdgeFlowRuntimeModule } from "./sessions";
import type { EdgeFlowPipelinePlan } from "./pipeline";
import type { EdgeFlowScheduler } from "./scheduler";

export const STREAM_POLICY = { latestOnly: 1, preserveAllRejectNew: 2, blockIfAllowed: 3 } as const;
export const STREAM_TOPOLOGY = { spsc: 1, mpsc: 2 } as const;
export const STREAM_SOURCE_STATE = {
  configured: 1, running: 2, paused: 3, stopped: 4, unavailable: 5, permissionDenied: 6, eos: 7, failed: 8,
} as const;
export const STREAM_SOURCE_COMMAND = {
  configure: 1, start: 2, pause: 3, resume: 4, stop: 5, restart: 6,
} as const;
export const STREAM_SOURCE_EVENT = {
  none: 0, started: 1, paused: 2, resumed: 3, stopped: 4, restarted: 5, unavailable: 6,
  permissionDenied: 7, eos: 8, failed: 9, duplicateCommand: 10, generationOverflow: 11,
} as const;
export const STREAM_PACKET_FLAG = {
  gap: 1, eos: 2, discontinuity: 4, timestampUnavailable: 8, deadlineExpired: 16,
} as const;

export interface StreamError {
  readonly status: number;
  readonly code: number;
  readonly field: string;
  readonly message: string;
}

export interface StreamEdgeConfig {
  readonly edgeId: string;
  readonly capacityItems: number;
  readonly capacityBytes: number;
  readonly policy?: number;
  readonly topology?: number;
  readonly producerMayBlock?: boolean;
  readonly maxPacketBytes?: number;
}

export interface StreamConfig {
  readonly streamId: string;
  readonly sourceId: string;
  readonly edges: StreamEdgeConfig[];
}

export interface StreamPacket {
  readonly streamId: string;
  readonly sourceId: string;
  readonly edgeId: string;
  readonly clockId: string;
  readonly generation: number;
  readonly sequence: number;
  readonly sourceTimestampNs: number;
  readonly timestampMappingValid: boolean;
  readonly clockMappingMethod: number;
  readonly mappedMonotonicNs: number;
  readonly payloadDtype: number;
  readonly payloadRank: number;
  readonly payloadDims: number[];
  readonly payloadBytes: number;
  readonly payloadToken: number;
  readonly flags: number;
  readonly gapStartSequence: number;
  readonly gapCount: number;
  readonly deadlineValid: boolean;
  readonly deadlineMonotonicNs: number;
}

export interface StreamSourceResult {
  readonly state: number;
  readonly event: number;
  readonly generation: number;
  readonly droppedPackets: number;
}

export interface StreamSourceState {
  readonly state: number;
  readonly lastEvent: number;
  readonly generation: number;
  readonly lastSequence: number;
  readonly sequenceValid: boolean;
}

export interface StreamStats {
  readonly edgeId: string;
  readonly capacityItems: number;
  readonly capacityBytes: number;
  readonly policy: number;
  readonly topology: number;
  readonly items: number;
  readonly bytes: number;
  readonly highWaterItems: number;
  readonly highWaterBytes: number;
  readonly acceptedPackets: number;
  readonly droppedPackets: number;
  readonly droppedBytes: number;
  readonly rejectedPackets: number;
  readonly staleGenerationRejected: number;
  readonly sequenceRejected: number;
  readonly deadlineRejected: number;
  readonly gapPackets: number;
  readonly gapSequences: number;
  readonly poppedPackets: number;
  readonly activePayloadTokens: number;
  readonly releasedPayloads: number;
  readonly doubleReleaseAttempts: number;
  readonly eosSeen: boolean;
}

export interface StreamSourceResultMessage {
  readonly status: number;
  readonly error: StreamError;
  readonly result?: StreamSourceResult;
}

export interface StreamSourceStateMessage {
  readonly status: number;
  readonly error: StreamError;
  readonly state?: StreamSourceState;
}

export interface StreamPacketMessage {
  readonly status: number;
  readonly error: StreamError;
  readonly packet?: StreamPacket;
}

export interface StreamPayloadMessage {
  readonly status: number;
  readonly error: StreamError;
  readonly size?: number;
  readonly dataBase64?: string;
}

export interface StreamStatsMessage {
  readonly status: number;
  readonly error: StreamError;
  readonly stats?: StreamStats;
}

export interface StreamPushInput {
  readonly edgeId: string;
  readonly generation: number;
  readonly sequence: number;
  readonly clockId?: string;
  readonly sourceTimestampNs?: number;
  readonly timestampMappingValid?: boolean;
  readonly clockMappingMethod?: number;
  readonly mappedMonotonicNs?: number;
  readonly payloadDims: number[];
  readonly data: Float32Array;
  readonly payloadDtype?: number;
  readonly payloadLayout?: number;
  readonly packetFlags?: number;
  readonly contractDigest?: string;
  readonly deadlineValid?: boolean;
  readonly deadlineMonotonicNs?: number;
  readonly nowMonotonicNs: number;
}

export interface StreamProcessorOptions {
  readonly stream: EdgeFlowStream;
  readonly edgeId: string;
  readonly plan: EdgeFlowPipelinePlan;
  readonly scheduler: EdgeFlowScheduler;
  readonly inputNodeId: number;
  readonly inputPortId?: string;
  readonly maxInflight?: number;
  readonly maxOutputs?: number;
  readonly maxOutputBytes?: number;
  readonly outputPolicy?: number;
}

export interface StreamProcessOutcome {
  readonly processed: boolean;
  readonly sequence: number;
  readonly generation: number;
  readonly runStatus: number;
  readonly outputsQueued: number;
  readonly staleDropped: number;
}

export interface StreamProcessOutcomeMessage {
  readonly status: number;
  readonly error: StreamError;
  readonly outcome?: StreamProcessOutcome;
}

export interface StreamResult {
  readonly generation: number;
  readonly sequence: number;
  readonly sourceTimestampNs: number;
  readonly outputCount: number;
  readonly outputBytes: number;
  readonly outputs: Float32TensorOutput[];
}

export interface StreamResultMessage {
  readonly status: number;
  readonly error: StreamError;
  readonly result?: StreamResult;
}

export interface StreamProcessorStats {
  readonly inflight: number;
  readonly outputItems: number;
  readonly outputBytes: number;
  readonly processedPackets: number;
  readonly staleResultsDropped: number;
  readonly schedulerRejected: number;
  readonly runFailures: number;
  readonly outputsDropped: number;
  readonly outputsRejected: number;
  readonly resultsPopped: number;
  readonly highWaterOutputItems: number;
  readonly highWaterOutputBytes: number;
}

export interface StreamProcessorStatsMessage {
  readonly status: number;
  readonly error: StreamError;
  readonly stats?: StreamProcessorStats;
}

export interface StreamPacketTextMessage {
  readonly status: number;
  readonly error: StreamError;
  readonly text: string;
}

export interface StreamPacketDeserializeMessage {
  readonly status: number;
  readonly error: StreamError;
  readonly packet?: StreamPacket;
}

/** Closeable owner of one M10 bounded stream handle. */
export class EdgeFlowStream {
  private handleValue: number | null;
  private readonly native: NativeEdgeFlowRuntimeModule;
  readonly config: StreamConfig;

  constructor(native: NativeEdgeFlowRuntimeModule, handle: number, config: StreamConfig) {
    this.native = native;
    this.handleValue = handle;
    this.config = config;
  }

  get isClosed(): boolean {
    return this.handleValue === null;
  }

  /** Opaque stream token for M10 stream processor configuration. */
  get handle(): number {
    if (this.handleValue === null) throw closedHandleError("stream");
    return this.handleValue;
  }

  private token(): number {
    return this.handle;
  }

  async sourceCommand(command: number, nowMonotonicNs: number): Promise<StreamSourceResultMessage> {
    return JSON.parse(await this.native.streamSourceCommand(this.token(), command, nowMonotonicNs)) as StreamSourceResultMessage;
  }

  async sourceEvent(event: number): Promise<StreamSourceResultMessage> {
    return JSON.parse(await this.native.streamSourceEvent(this.token(), event)) as StreamSourceResultMessage;
  }

  async sourceState(): Promise<StreamSourceStateMessage> {
    return JSON.parse(await this.native.streamSourceState(this.token())) as StreamSourceStateMessage;
  }

  async push(input: StreamPushInput): Promise<StreamPacketMessage> {
    const wire = JSON.parse(encodeFloat32TensorWire({ dims: input.payloadDims, data: input.data })) as {
      dtype: string;
      dims: number[];
      dataBase64: string;
    };
    const payload = {
      streamId: this.config.streamId,
      sourceId: this.config.sourceId,
      edgeId: input.edgeId,
      generation: input.generation,
      sequence: input.sequence,
      clockId: input.clockId ?? "host-monotonic",
      sourceTimestampNs: input.sourceTimestampNs ?? input.nowMonotonicNs,
      timestampMappingValid: input.timestampMappingValid ?? false,
      clockMappingMethod: input.clockMappingMethod ?? 0,
      mappedMonotonicNs: input.mappedMonotonicNs ?? input.nowMonotonicNs,
      payloadDtype: input.payloadDtype ?? 1,
      payloadLayout: input.payloadLayout ?? 3,
      payloadDims: wire.dims,
      payloadDataBase64: wire.dataBase64,
      contractDigest: input.contractDigest ?? "",
      packetFlags: input.packetFlags ?? 0,
      deadlineValid: input.deadlineValid ?? false,
      deadlineMonotonicNs: input.deadlineMonotonicNs ?? 0,
      nowMonotonicNs: input.nowMonotonicNs,
    };
    return JSON.parse(await this.native.streamPush(this.token(), JSON.stringify(payload))) as StreamPacketMessage;
  }

  async pop(edgeId: string, nowMonotonicNs: number): Promise<StreamPacketMessage> {
    return JSON.parse(await this.native.streamPop(this.token(), edgeId, nowMonotonicNs)) as StreamPacketMessage;
  }

  /** Reads the payload bytes for a popped packet token as float32 (call releasePacket after). */
  async payloadView(payloadToken: number): Promise<Float32TensorOutput | null> {
    const message = JSON.parse(await this.native.streamPayloadView(this.token(), payloadToken)) as StreamPayloadMessage;
    if (message.status !== 0 || typeof message.dataBase64 !== "string") return null;
    return decodeFloat32TensorWire(JSON.stringify({ dataBase64: message.dataBase64, byteLength: message.size ?? 0 }));
  }

  async releasePacket(payloadToken: number): Promise<{ status: number; error: StreamError }> {
    return JSON.parse(await this.native.streamPacketRelease(this.token(), payloadToken)) as { status: number; error: StreamError };
  }

  async edgeStats(edgeId: string): Promise<StreamStatsMessage> {
    return JSON.parse(await this.native.streamEdgeStats(this.token(), edgeId)) as StreamStatsMessage;
  }

  async edgeDrain(edgeId: string): Promise<{ status: number; error: StreamError; dropped: number }> {
    return JSON.parse(await this.native.streamEdgeDrain(this.token(), edgeId)) as {
      status: number;
      error: StreamError;
      dropped: number;
    };
  }

  async close(): Promise<void> {
    const current = this.handleValue;
    if (current === null) return;
    this.handleValue = null;
    await this.native.streamDestroy(current);
  }
}

export async function openStream(
  config: StreamConfig,
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<EdgeFlowStream> {
  const module = requireRuntimeNativeModule(native);
  const wire = {
    streamId: config.streamId,
    sourceId: config.sourceId,
    edges: config.edges.map((edge) => ({
      edgeId: edge.edgeId,
      capacityItems: edge.capacityItems,
      capacityBytes: edge.capacityBytes,
      policy: edge.policy ?? STREAM_POLICY.latestOnly,
      topology: edge.topology ?? STREAM_TOPOLOGY.spsc,
      producerMayBlock: edge.producerMayBlock ?? false,
      maxPacketBytes: edge.maxPacketBytes ?? 0,
    })),
  };
  const raw = await module.streamCreate(JSON.stringify(wire));
  if (typeof raw === "number") {
    if (raw === 0) {
      throw new EdgeFlowError(EdgeFlowStatus.internalError, "internal_error", "stream create returned no handle");
    }
    return new EdgeFlowStream(module, raw, config);
  }
  const parsed = JSON.parse(raw) as { status: number; error: StreamError; stream: number };
  throw new EdgeFlowError(parsed.status, "stream_error", parsed.error?.message ?? "stream create failed");
}

export async function streamPacketSerialize(
  packet: StreamPacket,
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<StreamPacketTextMessage> {
  return JSON.parse(
    await requireRuntimeNativeModule(native).streamPacketSerialize(JSON.stringify(packet)),
  ) as StreamPacketTextMessage;
}

export async function streamPacketDeserialize(
  text: string,
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<StreamPacketDeserializeMessage> {
  return JSON.parse(
    await requireRuntimeNativeModule(native).streamPacketDeserialize(text),
  ) as StreamPacketDeserializeMessage;
}

/** Closeable owner of one bounded M10 stream processor driving an M6 plan. */
export class EdgeFlowStreamProcessor {
  private handleValue: number | null;
  private readonly native: NativeEdgeFlowRuntimeModule;

  constructor(native: NativeEdgeFlowRuntimeModule, handle: number) {
    this.native = native;
    this.handleValue = handle;
  }

  get isClosed(): boolean {
    return this.handleValue === null;
  }

  private token(): number {
    if (this.handleValue === null) throw closedHandleError("stream processor");
    return this.handleValue;
  }

  async poll(nowMonotonicNs: number): Promise<StreamProcessOutcomeMessage> {
    return JSON.parse(await this.native.streamProcessPoll(this.token(), nowMonotonicNs)) as StreamProcessOutcomeMessage;
  }

  /** Pops the oldest processed result and decodes its float32 outputs (null when none). */
  async popResult(): Promise<StreamResult | null> {
    const message = JSON.parse(await this.native.streamResultPop(this.token())) as StreamResultMessage & {
      result?: StreamResult & { outputs: Array<{ dataBase64: string; byteLength: number }> };
    };
    if (message.status !== 0 || !message.result) return null;
    const outputs = message.result.outputs.map((item) => decodeFloat32TensorWire(JSON.stringify(item)));
    return { ...message.result, outputs };
  }

  async stats(): Promise<StreamProcessorStatsMessage> {
    return JSON.parse(await this.native.streamProcessorStatsGet(this.token())) as StreamProcessorStatsMessage;
  }

  async close(): Promise<void> {
    const current = this.handleValue;
    if (current === null) return;
    this.handleValue = null;
    await this.native.streamProcessorDestroy(current);
  }
}

export async function createStreamProcessor(
  options: StreamProcessorOptions,
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<EdgeFlowStreamProcessor> {
  const module = requireRuntimeNativeModule(native);
  const wire = {
    stream: options.stream.handle,
    edgeId: options.edgeId,
    plan: options.plan.handle,
    scheduler: options.scheduler.handle,
    inputNodeId: options.inputNodeId,
    inputPortId: options.inputPortId ?? "in",
    maxInflight: options.maxInflight ?? 1,
    maxOutputs: options.maxOutputs ?? 1,
    maxOutputBytes: options.maxOutputBytes ?? 1 << 20,
    outputPolicy: options.outputPolicy ?? STREAM_POLICY.preserveAllRejectNew,
  };
  const raw = await module.streamProcessorCreate(JSON.stringify(wire));
  if (typeof raw === "number") {
    if (raw === 0) {
      throw new EdgeFlowError(EdgeFlowStatus.internalError, "internal_error", "stream processor create returned no handle");
    }
    return new EdgeFlowStreamProcessor(module, raw);
  }
  const parsed = JSON.parse(raw) as { status: number; error: StreamError; processor: number };
  throw new EdgeFlowError(parsed.status, "stream_error", parsed.error?.message ?? "stream processor create failed");
}