// Still-photo analysis through the public EdgeFlow SDK surface only:
//   expo-image-manipulator (native crop + 192×192 resize)
//   -> jpeg-js (pure JS decode of the 192×192 crop; no Buffer needed with useTArray)
//   -> @harsimranjit/edgeflow-sdk M0 facade (createEngine / createPredictor / warm / predict)
//   -> photoMath.js (landmark mapping, measurable framing/lighting/sharpness facts, coach rules)
//
// No native EdgeFlow API is called directly and no raw frame ever crosses the bridge:
// the tensor is 192×192×3 float32 (~442 KB) and the result is 1405 floats.
import { ImageManipulator, SaveFormat } from "expo-image-manipulator";
import { decode as decodeJpeg } from "jpeg-js";
import { BUNDLED_FACEMESH_MODEL, EdgeFlowError } from "@harsimranjit/edgeflow-sdk";
import { edgeflow } from "./sdk";
import {
  COACH,
  MODEL,
  base64ToBytes,
  coach,
  decodeModelOutput,
  mapLandmarksToPhoto,
  measureFace,
  measureImageStats,
  toModelTensor,
} from "./photoMath.js";

export interface NormalizedLandmark {
  x: number;
  y: number;
  z: number;
}

export interface PhotoAnalysis {
  uri: string;
  width: number;
  height: number;
  crop: { side: number; offsetX: number; offsetY: number };
  landmarks: NormalizedLandmark[];
  presence: number;
  facePresent: boolean;
  face: {
    bbox: { minX: number; minY: number; maxX: number; maxY: number };
    widthFraction: number;
    heightFraction: number;
    centerX: number;
    centerY: number;
    dx: number;
    dy: number;
    rollDeg: number;
    clipped: boolean;
  } | null;
  image: {
    meanLuma: number;
    clippedDarkFraction: number;
    clippedBrightFraction: number;
    laplacianVariance: number;
    pixelsMeasured: number;
  };
  tips: { id: string; tone: string; text: string }[];
  timings: { analyzeMs: number; warmMs: number; predictMs: number };
  model: { name: string; version: string; sha256: string; trustStatus: string };
}

export class PhotoAnalysisError extends Error {
  readonly status: number | null;
  constructor(message: string, status: number | null = null) {
    super(message);
    this.name = "PhotoAnalysisError";
    this.status = status;
  }
}

export function describeAnalysisError(error: unknown): string {
  if (error instanceof EdgeFlowError) {
    return `EdgeFlow ${error.statusName}: ${error.message}`;
  }
  return error instanceof Error ? error.message : String(error);
}

/**
 * Runs the bundled FaceMesh model on a still photo and returns measured facts +
 * Photo Coach tips. The square crop is the centred square of the photo (the model
 * sees a 192×192 face crop; see docs/photo-coach.md for the mapping).
 */
export async function analyzePhoto(
  uri: string,
  width: number,
  height: number,
): Promise<PhotoAnalysis> {
  if (!edgeflow.available) {
    throw new PhotoAnalysisError(
      "EdgeFlow native module is not available in this build. A custom development build with the EdgeFlow native module is required.",
    );
  }
  if (!(width > 0) || !(height > 0)) {
    throw new PhotoAnalysisError("photo dimensions are unavailable");
  }
  const startedAt = Date.now();
  const side = Math.min(width, height);
  const offsetX = (width - side) / 2;
  const offsetY = (height - side) / 2;

  // 1. Native crop + resize to the model's 192×192 input; base64 JPEG for JS decode.
  const context = ImageManipulator.manipulate(uri);
  context.crop({ originX: offsetX, originY: offsetY, width: side, height: side });
  context.resize({ width: MODEL.side, height: MODEL.side });
  const rendered = await context.renderAsync();
  const saved = await rendered.saveAsync({
    base64: true,
    compress: 0.95,
    format: SaveFormat.JPEG,
  });
  if (!saved.base64) throw new PhotoAnalysisError("image crop could not be encoded");
  const decoded = decodeJpeg(base64ToBytes(saved.base64), {
    useTArray: true,
    formatAsRGBA: true,
    maxMemoryUsageInMB: 64,
  });
  if (decoded.width !== MODEL.side || decoded.height !== MODEL.side) {
    throw new PhotoAnalysisError(`unexpected crop size ${decoded.width}×${decoded.height}`);
  }
  const imageStats = measureImageStats(decoded.data, decoded.width, decoded.height);
  const tensor = toModelTensor(decoded.data, decoded.width, decoded.height, MODEL.side);

  // 2. EdgeFlow M0 inference, closed in `finally` on every path.
  const engine = await edgeflow.createEngine({ maxSessions: 1, storageRoot: "models" });
  let predictor;
  let warmMs = 0;
  let predictMs = 0;
  let output: Float32Array;
  try {
    predictor = await engine.createPredictor("facemesh.pte");
    const inputSpec = await predictor.inputSpec();
    const expected = [1, 3, MODEL.side, MODEL.side].join(",");
    if (inputSpec.shape.join(",") !== expected) {
      throw new PhotoAnalysisError(
        `model contract mismatch: expected [${expected}], got [${inputSpec.shape.join(",")}]`,
      );
    }
    const warmStart = Date.now();
    await predictor.warm();
    warmMs = Date.now() - warmStart;
    const predictStart = Date.now();
    output = await predictor.predict(tensor);
    predictMs = Date.now() - predictStart;
  } finally {
    if (predictor) await predictor.close().catch(() => undefined);
    await engine.close().catch(() => undefined);
  }

  // 3. Measured facts and coach tips.
  const { landmarks, presence } = decodeModelOutput(output);
  const normalized = mapLandmarksToPhoto(landmarks, { side, offsetX, offsetY }, { width, height });
  const facePresent = presence >= COACH.presenceThreshold;
  const face = facePresent ? measureFace(normalized) : null;
  const tips = coach({ facePresent, facePresence: presence, face, image: imageStats });

  return {
    uri,
    width,
    height,
    crop: { side, offsetX, offsetY },
    landmarks: normalized,
    presence,
    facePresent,
    face,
    image: imageStats,
    tips,
    timings: { analyzeMs: Date.now() - startedAt, warmMs, predictMs },
    model: {
      name: BUNDLED_FACEMESH_MODEL.name,
      version: BUNDLED_FACEMESH_MODEL.version,
      sha256: BUNDLED_FACEMESH_MODEL.sha256,
      trustStatus: BUNDLED_FACEMESH_MODEL.trustStatus,
    },
  };
}
