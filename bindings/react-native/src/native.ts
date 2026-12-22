// EdgeFlow native module lookup + legacy bridge codec adapter.
//
// The packaged iOS reference module uses React Native's legacy bridge, which has
// no typed-array argument type, so Float32Array payloads cross as base64 strings
// and are copied into/out of fresh Float32Arrays here. Non-payload methods pass
// through one-for-one; native error objects `{ code: "<number>", message }` are
// normalized to numeric `code` for the facade's EdgeFlowError mapping.
import type { LiveMetrics, NativeEdgeFlowModule } from "./types";

interface ReactNativeShim {
  TurboModuleRegistry?: { get?: (name: string) => unknown };
  NativeModules?: Record<string, unknown>;
}

const B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

function bytesToBase64(bytes: Uint8Array): string {
  let out = "";
  for (let i = 0; i < bytes.length; i += 3) {
    const b0 = bytes[i];
    const b1 = i + 1 < bytes.length ? bytes[i + 1] : 0;
    const b2 = i + 2 < bytes.length ? bytes[i + 2] : 0;
    out += B64[b0 >> 2];
    out += B64[((b0 & 3) << 4) | (b1 >> 4)];
    out += i + 1 < bytes.length ? B64[((b1 & 15) << 2) | (b2 >> 6)] : "=";
    out += i + 2 < bytes.length ? B64[b2 & 63] : "=";
  }
  return out;
}

function base64ToBytes(text: string): Uint8Array {
  const clean = text.replace(/=+$/, "");
  const out = new Uint8Array(Math.floor((clean.length * 3) / 4));
  let buffer = 0;
  let bits = 0;
  let index = 0;
  for (let i = 0; i < clean.length; i += 1) {
    const value = B64.indexOf(clean[i]);
    if (value < 0) throw new Error("invalid base64 payload");
    buffer = (buffer << 6) | value;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out[index] = (buffer >> bits) & 0xff;
      index += 1;
    }
  }
  return out.subarray(0, index);
}

function float32ToBase64(input: Float32Array): string {
  const copied = new Float32Array(input);
  return bytesToBase64(new Uint8Array(copied.buffer, copied.byteOffset, copied.byteLength));
}

function base64ToFloat32(text: string): Float32Array {
  const bytes = base64ToBytes(text);
  const aligned = new Uint8Array(bytes.length);
  aligned.set(bytes);
  return new Float32Array(aligned.buffer);
}

function normalizeError(error: unknown): unknown {
  if (error && typeof error === "object") {
    const record = error as { code?: unknown; message?: unknown; statusName?: unknown };
    const code = Number(record.code);
    if (Number.isFinite(code)) {
      return {
        code,
        message: record.message !== undefined ? String(record.message) : "",
        ...(typeof record.statusName === "string" ? { statusName: record.statusName } : {}),
      };
    }
  }
  return error;
}

function call<T>(fn: () => Promise<T>): Promise<T> {
  try {
    return Promise.resolve(fn()).catch((error) => {
      throw normalizeError(error);
    });
  } catch (error) {
    return Promise.reject(normalizeError(error));
  }
}

function wrapLegacy(raw: Record<string, any>): NativeEdgeFlowModule {
  const adapted: NativeEdgeFlowModule = {
    getConstants: () =>
      typeof raw.getConstants === "function"
        ? raw.getConstants()
        : { abiVersion: raw.abiVersion, version: raw.version },
    createEngine: (maxSessions, storageRoot) => call(() => raw.createEngine(maxSessions, storageRoot)),
    destroyEngine: (handle) => call(() => raw.destroyEngine(handle)),
    createPredictor: (engineHandle, modelName) =>
      call(() => raw.createPredictor(engineHandle, modelName)),
    warmPredictor: (handle) => call(() => raw.warmPredictor(handle)),
    predictorSpec: (handle, isInput) => call(() => raw.predictorSpec(handle, !!isInput)),
    predict: (handle, input) =>
      call(async () => base64ToFloat32(await raw.predict(handle, float32ToBase64(input)))),
    destroyPredictor: (handle) => call(() => raw.destroyPredictor(handle)),
    submit: (handle, input) =>
      call(() => raw.submit(handle, float32ToBase64(input))),
    pollRun: (handle) => call(() => raw.pollRun(handle)),
    waitRun: (handle, timeoutMs) => call(() => raw.waitRun(handle, timeoutMs)),
    cancelRun: (handle) => call(() => raw.cancelRun(handle)),
    runResult: (handle) => call(async () => base64ToFloat32(await raw.runResult(handle))),
    releaseRun: (handle) => call(() => raw.releaseRun(handle)),
  };
  if (typeof raw.getLiveStats === "function") {
    adapted.getLiveStats = () => call<LiveMetrics>(() => raw.getLiveStats());
  }
  return adapted;
}

export function loadDefaultNativeModule(): NativeEdgeFlowModule | null {
  if (typeof require !== "function") return null;
  try {
    const rn = require("react-native") as ReactNativeShim;
    const turbo = rn?.TurboModuleRegistry?.get?.("EdgeFlow");
    const legacy = rn?.NativeModules?.EdgeFlow;
    const candidate = turbo ?? legacy ?? null;
    if (candidate !== null && typeof candidate === "object") {
      return wrapLegacy(candidate as Record<string, any>);
    }
    return null;
  } catch {
    return null;
  }
}
