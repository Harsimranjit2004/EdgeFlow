// Host tests for the M10 stream facade (EdgeFlowRuntime native module).
import test from "node:test";
import assert from "node:assert/strict";
import {
  EdgeFlowError,
  EdgeFlowStatus,
  STREAM_PACKET_FLAG,
  STREAM_POLICY,
  STREAM_SOURCE_COMMAND,
  STREAM_SOURCE_EVENT,
  STREAM_SOURCE_STATE,
  createStreamProcessor,
  openStream,
  streamPacketDeserialize,
  streamPacketSerialize,
} from "../src/index";
import type {
  EdgeFlowPipelinePlan,
  EdgeFlowScheduler,
  NativeEdgeFlowRuntimeModule,
  StreamPacket,
} from "../src/index";

const ERROR = { status: 0, code: 0, field: "", message: "" };
const PACKET: StreamPacket = {
  streamId: "lens.frames", sourceId: "lens.still", edgeId: "in", clockId: "host-monotonic",
  generation: 1, sequence: 1, sourceTimestampNs: 1000, timestampMappingValid: false, clockMappingMethod: 0,
  mappedMonotonicNs: 1000, payloadDtype: 1, payloadRank: 1, payloadDims: [2], payloadBytes: 8, payloadToken: 42,
  flags: 0, gapStartSequence: 0, gapCount: 0, deadlineValid: false, deadlineMonotonicNs: 0,
};

function makeFake() {
  const calls: Array<{ method: string; args: unknown[] }> = [];
  const destroyed: number[] = [];
  const record = (method: string, args: unknown[]) => calls.push({ method, args });
  const payloadBytes = Buffer.from(new Float32Array([2.5, -1.5]).buffer);
  const outBytes = Buffer.from(new Float32Array([9, 8]).buffer);
  const raw = {
    streamCreate: async (configJson: string) => {
      record("streamCreate", [configJson]);
      return 801;
    },
    streamDestroy: async (h: number) => {
      record("streamDestroy", [h]);
      destroyed.push(h);
    },
    streamSourceCommand: async (h: number, command: number, now: number) => {
      record("streamSourceCommand", [h, command, now]);
      return JSON.stringify({ status: 0, error: ERROR, result: { state: STREAM_SOURCE_STATE.running, event: 1, generation: 1, droppedPackets: 0 } });
    },
    streamSourceEvent: async (h: number, event: number) => {
      record("streamSourceEvent", [h, event]);
      return JSON.stringify({ status: 0, error: ERROR, result: { state: STREAM_SOURCE_STATE.eos, event, generation: 1, droppedPackets: 0 } });
    },
    streamSourceState: async (h: number) => {
      record("streamSourceState", [h]);
      return JSON.stringify({ status: 0, error: ERROR, state: { state: STREAM_SOURCE_STATE.running, lastEvent: 1, generation: 1, lastSequence: 1, sequenceValid: true } });
    },
    streamPush: async (h: number, pushJson: string) => {
      record("streamPush", [h, pushJson]);
      const parsed = JSON.parse(pushJson) as { payloadDims: number[]; payloadDataBase64: string };
      const bytes = Buffer.from(parsed.payloadDataBase64, "base64");
      return JSON.stringify({ status: 0, error: ERROR, packet: { ...PACKET, payloadDims: parsed.payloadDims, payloadBytes: bytes.length } });
    },
    streamPop: async (h: number, edge: string, now: number) => {
      record("streamPop", [h, edge, now]);
      return JSON.stringify({ status: 0, error: ERROR, packet: PACKET });
    },
    streamPayloadView: async (h: number, token: number) => {
      record("streamPayloadView", [h, token]);
      return JSON.stringify({ status: 0, error: ERROR, size: payloadBytes.length, dataBase64: payloadBytes.toString("base64") });
    },
    streamPacketRelease: async (h: number, token: number) => {
      record("streamPacketRelease", [h, token]);
      return JSON.stringify({ status: 0, error: ERROR });
    },
    streamPacketSerialize: async (packetJson: string) => {
      record("streamPacketSerialize", [packetJson]);
      return JSON.stringify({ status: 0, error: ERROR, text: "edgeflow.stream.packet.v1\nsequence=1\n" });
    },
    streamPacketDeserialize: async (text: string) => {
      record("streamPacketDeserialize", [text]);
      return JSON.stringify({ status: 0, error: ERROR, packet: PACKET });
    },
    streamEdgeStats: async (h: number, edge: string) => {
      record("streamEdgeStats", [h, edge]);
      return JSON.stringify({ status: 0, error: ERROR, stats: { edgeId: edge, items: 1, acceptedPackets: 2, droppedPackets: 1, rejectedPackets: 0, activePayloadTokens: 1, eosSeen: false } });
    },
    streamEdgeDrain: async (h: number, edge: string) => {
      record("streamEdgeDrain", [h, edge]);
      return JSON.stringify({ status: 0, error: ERROR, dropped: 1 });
    },
    streamProcessorCreate: async (configJson: string) => {
      record("streamProcessorCreate", [configJson]);
      return 901;
    },
    streamProcessorDestroy: async (h: number) => {
      record("streamProcessorDestroy", [h]);
      destroyed.push(h);
    },
    streamProcessPoll: async (h: number, now: number) => {
      record("streamProcessPoll", [h, now]);
      return JSON.stringify({ status: 0, error: ERROR, outcome: { processed: true, sequence: 1, generation: 1, runStatus: 1, outputsQueued: 1, staleDropped: 0 } });
    },
    streamResultPop: async (h: number) => {
      record("streamResultPop", [h]);
      return JSON.stringify({
        status: 0, error: ERROR,
        result: { generation: 1, sequence: 1, sourceTimestampNs: 1000, outputCount: 1, outputBytes: outBytes.length, outputs: [{ dataBase64: outBytes.toString("base64"), byteLength: outBytes.length }] },
      });
    },
    streamProcessorStatsGet: async (h: number) => {
      record("streamProcessorStatsGet", [h]);
      return JSON.stringify({ status: 0, error: ERROR, stats: { processedPackets: 1, outputItems: 0, resultsPopped: 1 } });
    },
  };
  return { native: raw as unknown as NativeEdgeFlowRuntimeModule, calls, destroyed };
}

const CONFIG = {
  streamId: "lens.frames",
  sourceId: "lens.still",
  edges: [{ edgeId: "in", capacityItems: 2, capacityBytes: 4096, policy: STREAM_POLICY.latestOnly }],
};

test("M10 stream: create config, source lifecycle, push/pop with payload token, stats and close", async () => {
  const f = makeFake();
  const stream = await openStream(CONFIG, f.native);
  const wire = JSON.parse(f.calls[0].args[0] as string) as { streamId: string; edges: Array<{ policy: number; topology: number }> };
  assert.equal(wire.streamId, "lens.frames");
  assert.equal(wire.edges[0].policy, STREAM_POLICY.latestOnly);
  assert.equal(wire.edges[0].topology, 1);

  const started = await stream.sourceCommand(STREAM_SOURCE_COMMAND.start, 1000);
  assert.equal(started.result?.state, STREAM_SOURCE_STATE.running);
  const eos = await stream.sourceEvent(STREAM_SOURCE_EVENT.eos);
  assert.equal(eos.result?.event, STREAM_SOURCE_EVENT.eos);
  const state = await stream.sourceState();
  assert.equal(state.state?.sequenceValid, true);

  const pushed = await stream.push({
    edgeId: "in", generation: 1, sequence: 1, payloadDims: [2], data: new Float32Array([1.25, 2.25]), nowMonotonicNs: 1000,
    packetFlags: STREAM_PACKET_FLAG.discontinuity,
  });
  assert.equal(pushed.status, 0);
  assert.equal(pushed.packet?.payloadToken, 42);
  const pushWire = JSON.parse(f.calls.find((c) => c.method === "streamPush")!.args[1] as string) as {
    streamId: string; sourceId: string; payloadDims: number[]; payloadDataBase64: string; payloadDtype: number; packetFlags: number;
  };
  assert.equal(pushWire.streamId, "lens.frames");
  assert.equal(pushWire.sourceId, "lens.still");
  assert.deepEqual(pushWire.payloadDims, [2]);
  assert.equal(pushWire.payloadDtype, 1);
  assert.equal(pushWire.packetFlags, STREAM_PACKET_FLAG.discontinuity);
  assert.deepEqual(Array.from(Buffer.from(pushWire.payloadDataBase64, "base64")), Array.from(Buffer.from(new Float32Array([1.25, 2.25]).buffer)));

  const popped = await stream.pop("in", 1100);
  assert.equal(popped.packet?.payloadToken, 42);
  const view = await stream.payloadView(42);
  assert.ok(view);
  assert.ok(Math.abs(view.data[0] - 2.5) < 1e-6);
  assert.ok(Math.abs(view.data[1] - -1.5) < 1e-6);
  await stream.releasePacket(42);
  assert.equal(f.calls.some((c) => c.method === "streamPacketRelease" && c.args[1] === 42), true);

  const stats = await stream.edgeStats("in");
  assert.equal(stats.stats?.droppedPackets, 1);
  const drained = await stream.edgeDrain("in");
  assert.equal(drained.dropped, 1);

  const serialized = await streamPacketSerialize(PACKET, f.native);
  assert.match(serialized.text, /edgeflow\.stream\.packet\.v1/);
  assert.equal((await streamPacketDeserialize("x", f.native)).packet?.payloadToken, 42);

  await stream.close();
  await stream.close();
  assert.deepEqual(f.destroyed, [801]);
  await assert.rejects(
    () => stream.edgeStats("in"),
    (error: unknown) => error instanceof EdgeFlowError && error.status === EdgeFlowStatus.invalidHandle,
  );
});

test("M10 stream processor: create with plan/scheduler handles, poll, pop result, stats and close", async () => {
  const f = makeFake();
  const stream = await openStream(CONFIG, f.native);
  const plan = { handle: 802 } as unknown as EdgeFlowPipelinePlan;
  const scheduler = { handle: 601 } as unknown as EdgeFlowScheduler;
  const processor = await createStreamProcessor(
    { stream, edgeId: "in", plan, scheduler, inputNodeId: 1, inputPortId: "in", maxOutputs: 1, maxOutputBytes: 65536 },
    f.native,
  );
  const wire = JSON.parse(f.calls.find((c) => c.method === "streamProcessorCreate")!.args[0] as string) as {
    stream: number; plan: number; scheduler: number; inputNodeId: number; outputPolicy: number; maxOutputBytes: number;
  };
  assert.equal(wire.stream, 801);
  assert.equal(wire.plan, 802);
  assert.equal(wire.scheduler, 601);
  assert.equal(wire.inputNodeId, 1);
  assert.equal(wire.outputPolicy, STREAM_POLICY.preserveAllRejectNew);
  assert.equal(wire.maxOutputBytes, 65536);

  const poll = await processor.poll(5000);
  assert.equal(poll.outcome?.processed, true);
  assert.equal(poll.outcome?.runStatus, 1);
  const result = await processor.popResult();
  assert.ok(result);
  assert.equal(result.outputs.length, 1);
  assert.ok(Math.abs(result.outputs[0].data[0] - 9) < 1e-6);
  assert.ok(Math.abs(result.outputs[0].data[1] - 8) < 1e-6);
  const stats = await processor.stats();
  assert.equal(stats.stats?.resultsPopped, 1);
  await processor.close();
  await processor.close();
  assert.equal(f.destroyed.filter((h) => h === 901).length, 1);
  await stream.close();
});

test("M10 openStream surfaces structured create failure as EdgeFlowError", async () => {
  const raw = {
    streamCreate: async () => JSON.stringify({ status: 1, error: { status: 1, code: 2, field: "edges", message: "invalid edge capacity" }, stream: 0 }),
  };
  await assert.rejects(
    () => openStream(CONFIG, raw as unknown as NativeEdgeFlowRuntimeModule),
    (error: unknown) => error instanceof EdgeFlowError && error.status === 1 && error.message === "invalid edge capacity",
  );
});
