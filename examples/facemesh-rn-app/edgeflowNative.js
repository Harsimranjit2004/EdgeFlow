// JS adapter between the W7-A04 native module contract and the iOS bridge
// module (native/ios/EdgeFlowModule.mm).
//
// The legacy React Native bridge has no typed-array type, so Float32Array
// payloads cross the bridge as base64 strings and are copied into/out of fresh
// Float32Arrays here. Every other method forwards one call and maps the native
// rejection (`{ code: "<number>", message }`) to the numeric `code` payload the
// facade expects.
import { NativeModules } from "react-native";

const B64_ALPHABET = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

function bytesToBase64(bytes) {
  let out = "";
  for (let i = 0; i < bytes.length; i += 3) {
    const b0 = bytes[i];
    const b1 = i + 1 < bytes.length ? bytes[i + 1] : 0;
    const b2 = i + 2 < bytes.length ? bytes[i + 2] : 0;
    out += B64_ALPHABET[b0 >> 2];
    out += B64_ALPHABET[((b0 & 3) << 4) | (b1 >> 4)];
    out += i + 1 < bytes.length ? B64_ALPHABET[((b1 & 15) << 2) | (b2 >> 6)] : "=";
    out += i + 2 < bytes.length ? B64_ALPHABET[b2 & 63] : "=";
  }
  return out;
}

function base64ToBytes(text) {
  const clean = text.replace(/=+$/, "");
  const out = new Uint8Array(Math.floor((clean.length * 3) / 4));
  let buffer = 0;
  let bits = 0;
  let index = 0;
  for (let i = 0; i < clean.length; i += 1) {
    const value = B64_ALPHABET.indexOf(clean[i]);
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

function float32ToBase64(input) {
  const copied = new Float32Array(input);
  return bytesToBase64(new Uint8Array(copied.buffer, copied.byteOffset, copied.byteLength));
}

function base64ToFloat32(text) {
  const bytes = base64ToBytes(text);
  const aligned = new Uint8Array(bytes.length);
  aligned.set(bytes);
  return new Float32Array(aligned.buffer);
}

function mapError(error) {
  const code = Number(error && error.code);
  if (Number.isFinite(code)) {
    return { code, message: String((error && error.message) || "") };
  }
  return error;
}

/**
 * Preprocesses a camera JPEG (base64) into the model's input tensor plus crop
 * metadata. iOS Vision detects the largest face and crops a square with ~25 %
 * margin around it (centre crop fallback when no face); the crop is resized to
 * 192x192 channels-first RGB float32 in [0,1]. `meta` maps crop pixels to
 * oriented image pixels so landmarks can be drawn over the camera preview.
 */
export async function preprocessImageBase64(jpegBase64) {
  const native = NativeModules.EdgeFlow;
  if (!native || typeof native.preprocessImage !== "function") {
    throw { code: 5, message: "EdgeFlow image preprocessing is unavailable" };
  }
  try {
    const payload = await native.preprocessImage(jpegBase64);
    return {
      input: base64ToFloat32(payload.input),
      meta: {
        faceDetected: payload.faceDetected === true,
        cropX: payload.cropX,
        cropY: payload.cropY,
        side: payload.side,
        imageWidth: payload.imageWidth,
        imageHeight: payload.imageHeight,
      },
    };
  } catch (error) {
    throw mapError(error);
  }
}

export function createEdgeFlowNativeModule() {
  const native = NativeModules.EdgeFlow;
  if (!native || typeof native !== "object") return null;

  const invoke = (call) => {
    try {
      return Promise.resolve(call()).catch((error) => {
        throw mapError(error);
      });
    } catch (error) {
      return Promise.reject(mapError(error));
    }
  };

  return {
    getConstants: () =>
      typeof native.getConstants === "function"
        ? native.getConstants()
        : { abiVersion: native.abiVersion, version: native.version },
    createEngine: (maxSessions, storageRoot) =>
      invoke(() => native.createEngine(maxSessions, storageRoot)),
    destroyEngine: (engineHandle) => invoke(() => native.destroyEngine(engineHandle)),
    createPredictor: (engineHandle, modelName) =>
      invoke(() => native.createPredictor(engineHandle, modelName)),
    warmPredictor: (predictorHandle) => invoke(() => native.warmPredictor(predictorHandle)),
    predictorSpec: (predictorHandle, isInput) =>
      invoke(() => native.predictorSpec(predictorHandle, !!isInput)),
    predict: (predictorHandle, input) =>
      invoke(async () => base64ToFloat32(await native.predict(predictorHandle, float32ToBase64(input)))),
    destroyPredictor: (predictorHandle) => invoke(() => native.destroyPredictor(predictorHandle)),
    submit: (predictorHandle, input) =>
      invoke(() => native.submit(predictorHandle, float32ToBase64(input))),
    pollRun: (runHandle) => invoke(() => native.pollRun(runHandle)),
    waitRun: (runHandle, timeoutMs) => invoke(() => native.waitRun(runHandle, timeoutMs)),
    cancelRun: (runHandle) => invoke(() => native.cancelRun(runHandle)),
    runResult: (runHandle) =>
      invoke(async () => base64ToFloat32(await native.runResult(runHandle))),
    releaseRun: (runHandle) => invoke(() => native.releaseRun(runHandle)),
  };
}
