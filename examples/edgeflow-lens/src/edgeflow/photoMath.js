// Pure math for on-device still-photo analysis. No React Native or Expo imports, so
// the same functions run in the app and in `node --test` (see tests/photo-math.test.mjs).
//
// Photo Coach rules are deliberately explicit, measurable thresholds rather than a
// "quality score": every tip maps to one computed value that the UI shows alongside it.

export const MODEL = {
  side: 192,
  landmarks: 468,
  outputFloats: 468 * 3 + 1,
};

/** Photo Coach thresholds. Documented in docs/photo-coach.md; change only with tests. */
export const COACH = {
  presenceThreshold: 0.5,
  minFaceWidth: 0.18,
  maxFaceWidth: 0.78,
  maxOffsetX: 0.12,
  maxOffsetY: 0.14,
  maxRollDeg: 12,
  minMeanLuma: 60,
  maxMeanLuma: 215,
  maxClippedFraction: 0.25,
  minLaplacianVariance: 35,
  targetCenterX: 0.5,
  targetCenterY: 0.45,
  edgeMargin: 0.02,
};

const B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

/** Decodes base64 into bytes without Buffer (Hermes has no Buffer global). */
export function base64ToBytes(text) {
  const clean = String(text).replace(/[^A-Za-z0-9+/]/g, "");
  const out = new Uint8Array(Math.floor((clean.length * 3) / 4));
  let buffer = 0;
  let bits = 0;
  let idx = 0;
  for (let i = 0; i < clean.length; i += 1) {
    const value = B64.indexOf(clean[i]);
    if (value < 0) continue;
    buffer = (buffer << 6) | value;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out[idx] = (buffer >> bits) & 0xff;
      idx += 1;
    }
  }
  return out.subarray(0, idx);
}

/**
 * Resizes an RGBA8 image to `side`×`side` (bilinear) and packs it as the model's
 * `[1,3,side,side]` float32 RGB-in-[0,1] channels-first tensor.
 */
export function toModelTensor(rgba, width, height, side = MODEL.side) {
  if (width <= 0 || height <= 0 || rgba.length < width * height * 4) {
    throw new Error("invalid image buffer");
  }
  const plane = side * side;
  const tensor = new Float32Array(plane * 3);
  const sx = width / side;
  const sy = height / side;
  for (let y = 0; y < side; y += 1) {
    const fy = Math.min(Math.max((y + 0.5) * sy - 0.5, 0), height - 1);
    const y0 = Math.floor(fy);
    const y1 = Math.min(y0 + 1, height - 1);
    const wy = fy - y0;
    for (let x = 0; x < side; x += 1) {
      const fx = Math.min(Math.max((x + 0.5) * sx - 0.5, 0), width - 1);
      const x0 = Math.floor(fx);
      const x1 = Math.min(x0 + 1, width - 1);
      const wx = fx - x0;
      const i00 = (y0 * width + x0) * 4;
      const i10 = (y0 * width + x1) * 4;
      const i01 = (y1 * width + x0) * 4;
      const i11 = (y1 * width + x1) * 4;
      const w00 = (1 - wx) * (1 - wy);
      const w10 = wx * (1 - wy);
      const w01 = (1 - wx) * wy;
      const w11 = wx * wy;
      const o = y * side + x;
      for (let c = 0; c < 3; c += 1) {
        const value =
          rgba[i00 + c] * w00 + rgba[i10 + c] * w10 + rgba[i01 + c] * w01 + rgba[i11 + c] * w11;
        tensor[c * plane + o] = value / 255;
      }
    }
  }
  return tensor;
}

/** Splits the `[1,1405]` FaceMesh output into 468 landmarks (model-pixel space) + presence. */
export function decodeModelOutput(output) {
  if (!output || output.length < MODEL.outputFloats) {
    throw new Error(`unexpected FaceMesh output length: ${output ? output.length : 0}`);
  }
  const landmarks = new Array(MODEL.landmarks);
  for (let i = 0; i < MODEL.landmarks; i += 1) {
    landmarks[i] = { x: output[i * 3], y: output[i * 3 + 1], z: output[i * 3 + 2] };
  }
  return { landmarks, presence: output[MODEL.landmarks * 3] };
}

/**
 * Maps model-space landmarks (0..192 square crop) to photo-normalised coordinates
 * (0..1 of the full photo). `crop` is the square crop taken from the photo.
 */
export function mapLandmarksToPhoto(landmarks, crop, photo) {
  const cropScale = crop.side / MODEL.side;
  return landmarks.map((point) => ({
    x: (crop.offsetX + point.x * cropScale) / photo.width,
    y: (crop.offsetY + point.y * cropScale) / photo.height,
    z: point.z,
  }));
}

/** Mean luminance, clipped-pixel fractions and Laplacian variance on the analysis crop. */
export function measureImageStats(rgba, width, height) {
  const count = width * height;
  const luma = new Float32Array(count);
  let sum = 0;
  let dark = 0;
  let bright = 0;
  for (let i = 0; i < count; i += 1) {
    const r = rgba[i * 4];
    const g = rgba[i * 4 + 1];
    const b = rgba[i * 4 + 2];
    const y = 0.299 * r + 0.587 * g + 0.114 * b;
    luma[i] = y;
    sum += y;
    if (y < 12) dark += 1;
    if (y > 243) bright += 1;
  }
  const meanLuma = count > 0 ? sum / count : 0;
  let lapSum = 0;
  let lapSq = 0;
  let lapCount = 0;
  for (let y = 1; y < height - 1; y += 1) {
    for (let x = 1; x < width - 1; x += 1) {
      const i = y * width + x;
      const lap = 4 * luma[i] - luma[i - 1] - luma[i + 1] - luma[i - width] - luma[i + width];
      lapSum += lap;
      lapSq += lap * lap;
      lapCount += 1;
    }
  }
  const lapMean = lapCount > 0 ? lapSum / lapCount : 0;
  const laplacianVariance = lapCount > 0 ? lapSq / lapCount - lapMean * lapMean : 0;
  return {
    meanLuma,
    clippedDarkFraction: count > 0 ? dark / count : 0,
    clippedBrightFraction: count > 0 ? bright / count : 0,
    laplacianVariance,
    pixelsMeasured: count,
  };
}

/** Face-box geometry in photo-normalised units: size, centring, roll and edge clipping. */
export function measureFace(landmarksNormalized) {
  if (!landmarksNormalized || landmarksNormalized.length === 0) return null;
  let minX = 1;
  let minY = 1;
  let maxX = 0;
  let maxY = 0;
  for (const point of landmarksNormalized) {
    if (point.x < minX) minX = point.x;
    if (point.x > maxX) maxX = point.x;
    if (point.y < minY) minY = point.y;
    if (point.y > maxY) maxY = point.y;
  }
  const widthFraction = maxX - minX;
  const heightFraction = maxY - minY;
  const centerX = (minX + maxX) / 2;
  const centerY = (minY + maxY) / 2;
  // Eye corners: 33 (image-left eye outer), 362 (image-right eye outer).
  const left = landmarksNormalized[33];
  const right = landmarksNormalized[362];
  const rollDeg = (Math.atan2(right.y - left.y, right.x - left.x) * 180) / Math.PI;
  const m = COACH.edgeMargin;
  const clipped = minX < m || minY < m || maxX > 1 - m || maxY > 1 - m;
  return {
    bbox: { minX, minY, maxX, maxY },
    widthFraction,
    heightFraction,
    centerX,
    centerY,
    dx: centerX - COACH.targetCenterX,
    dy: centerY - COACH.targetCenterY,
    rollDeg,
    clipped,
  };
}

/**
 * Turns measured facts into short, actionable tips. Every tip is tied to a value in
 * `metrics` (face.widthFraction, face.dx/dy, face.rollDeg, image.meanLuma, ...).
 * `metrics` is `{ facePresent, facePresence, face, image }`.
 */
export function coach(metrics) {
  const face = metrics.face;
  const image = metrics.image;
  if (!metrics.facePresent || !face) {
    return [
      {
        id: "no_face",
        tone: "info",
        text: "Point the camera at a face so the coach can measure framing and lighting.",
      },
    ];
  }
  const tips = [];
  if (face.widthFraction < COACH.minFaceWidth) {
    tips.push({ id: "move_closer", tone: "tip", text: "Move closer — the face is small in the frame." });
  } else if (face.widthFraction > COACH.maxFaceWidth) {
    tips.push({ id: "step_back", tone: "tip", text: "Step back a little — the face fills most of the frame." });
  }
  if (Math.abs(face.dx) > COACH.maxOffsetX || Math.abs(face.dy) > COACH.maxOffsetY) {
    const where =
      Math.abs(face.dx) > COACH.maxOffsetX
        ? face.dx > 0
          ? "left"
          : "right"
        : face.dy > 0
          ? "up"
          : "down";
    tips.push({ id: "center_subject", tone: "tip", text: `Center the subject — move the camera ${where} a bit.` });
  }
  if (face.clipped) {
    tips.push({ id: "whole_face", tone: "tip", text: "Keep the whole face in frame." });
  }
  if (Math.abs(face.rollDeg) > COACH.maxRollDeg) {
    tips.push({ id: "level", tone: "tip", text: "Level the camera — the face is tilted." });
  }
  if (image) {
    const tooDark =
      image.meanLuma < COACH.minMeanLuma || image.clippedDarkFraction > COACH.maxClippedFraction;
    const tooBright =
      image.meanLuma > COACH.maxMeanLuma || image.clippedBrightFraction > COACH.maxClippedFraction;
    if (tooDark) {
      tips.push({ id: "lighting_dark", tone: "warn", text: "Improve lighting — the photo is dark." });
    } else if (tooBright) {
      tips.push({ id: "lighting_bright", tone: "warn", text: "Soften the light — bright areas are blown out." });
    }
    if (image.laplacianVariance < COACH.minLaplacianVariance) {
      tips.push({ id: "hold_still", tone: "warn", text: "Hold still — the photo looks soft." });
    }
  }
  if (tips.length === 0) {
    tips.push({ id: "good_framing", tone: "ok", text: "Good framing — face centered, lighting even, image sharp." });
  }
  return tips;
}

/**
 * Rect used to draw an image with `resizeMode: "contain"` inside a container:
 * returns the letterboxed image rect in container coordinates.
 */
export function fitRect(containerWidth, containerHeight, imageWidth, imageHeight) {
  if (containerWidth <= 0 || containerHeight <= 0 || imageWidth <= 0 || imageHeight <= 0) {
    return { x: 0, y: 0, width: 0, height: 0 };
  }
  const scale = Math.min(containerWidth / imageWidth, containerHeight / imageHeight);
  const width = imageWidth * scale;
  const height = imageHeight * scale;
  return {
    x: (containerWidth - width) / 2,
    y: (containerHeight - height) / 2,
    width,
    height,
  };
}
