import assert from "node:assert/strict";
import test from "node:test";
import {
  COACH,
  MODEL,
  base64ToBytes,
  coach,
  decodeModelOutput,
  fitRect,
  mapLandmarksToPhoto,
  measureFace,
  measureImageStats,
  toModelTensor,
} from "../src/edgeflow/photoMath.js";

function flatImage(width, height, [r, g, b]) {
  const rgba = new Uint8Array(width * height * 4);
  for (let i = 0; i < width * height; i += 1) {
    rgba[i * 4] = r;
    rgba[i * 4 + 1] = g;
    rgba[i * 4 + 2] = b;
    rgba[i * 4 + 3] = 255;
  }
  return rgba;
}

function checkerImage(width, height) {
  const rgba = new Uint8Array(width * height * 4);
  for (let y = 0; y < height; y += 1) {
    for (let x = 0; x < width; x += 1) {
      const v = (x + y) % 2 === 0 ? 240 : 10;
      const i = (y * width + x) * 4;
      rgba[i] = v;
      rgba[i + 1] = v;
      rgba[i + 2] = v;
      rgba[i + 3] = 255;
    }
  }
  return rgba;
}

function syntheticLandmarks(centerX, centerY, size) {
  // 468 landmarks: a square "face" of side `size` centred at (centerX, centerY) in
  // photo-normalised space, plus the two eye corners used for roll (index 33/362).
  const lm = new Array(MODEL.landmarks);
  for (let i = 0; i < MODEL.landmarks; i += 1) {
    lm[i] = { x: centerX - size / 2 + ((i % 10) / 9) * size, y: centerY - size / 2 + (i / 467) * size, z: 0 };
  }
  lm[33] = { x: centerX - size / 4, y: centerY, z: 0 };
  lm[362] = { x: centerX + size / 4, y: centerY, z: 0 };
  return lm;
}

test("MODEL contract matches the bundled FaceMesh tensor layout", () => {
  assert.equal(MODEL.side, 192);
  assert.equal(MODEL.landmarks, 468);
  assert.equal(MODEL.outputFloats, 1405);
});

test("base64ToBytes decodes standard base64 without Buffer", () => {
  const bytes = base64ToBytes("AAECAwQ=");
  assert.deepEqual(Array.from(bytes), [0, 1, 2, 3, 4]);
  assert.equal(typeof globalThis.Buffer !== "undefined" && bytes instanceof Uint8Array, true);
});

test("toModelTensor packs CHW RGB floats in [0,1] and resizes", () => {
  const rgba = new Uint8Array([
    255, 0, 0, 255, 0, 255, 0, 255,
    0, 0, 255, 255, 255, 255, 255, 255,
  ]);
  const tensor = toModelTensor(rgba, 2, 2, 2);
  assert.equal(tensor.length, 2 * 2 * 3);
  // pixel (0,0) red, (1,0) green, (0,1) blue, (1,1) white
  assert.equal(tensor[0], 1); // R at (0,0)
  assert.equal(tensor[1], 0); // G at (0,0)
  assert.equal(tensor[3], 1); // R plane, pixel (1,1) white
  assert.equal(tensor[4 + 1], 1); // G plane pixel index 1 = (1,0) green
  assert.equal(tensor[8 + 2], 1); // B plane pixel index 2 = (0,1) blue
  const big = toModelTensor(flatImage(4, 4, [128, 64, 32]), 4, 4, 2);
  assert.equal(big.length, 12);
  assert.ok(Math.abs(big[0] - 128 / 255) < 1e-5);
  assert.ok(Math.abs(big[4] - 64 / 255) < 1e-5);
  assert.ok(Math.abs(big[8] - 32 / 255) < 1e-5);
});

test("decodeModelOutput splits 468 landmarks + presence and rejects short buffers", () => {
  const out = new Float32Array(MODEL.outputFloats);
  out[0] = 96;
  out[1] = 48;
  out[1404] = 0.98;
  const decoded = decodeModelOutput(out);
  assert.equal(decoded.landmarks.length, 468);
  assert.deepEqual(decoded.landmarks[0], { x: 96, y: 48, z: 0 });
  assert.ok(Math.abs(decoded.presence - 0.98) < 1e-6);
  assert.throws(() => decodeModelOutput(new Float32Array(3)), /unexpected FaceMesh output/);
});

test("mapLandmarksToPhoto maps a centred square crop back to photo space", () => {
  const landmarks = [{ x: 96, y: 48, z: 0 }];
  const mapped = mapLandmarksToPhoto(
    landmarks,
    { side: 400, offsetX: 100, offsetY: 0 },
    { width: 600, height: 400 },
  );
  // 96/192 * 400 = 200 -> photo px 300 -> /600 = 0.5 ; y 48/192*400 = 100 -> /400 = 0.25
  assert.ok(Math.abs(mapped[0].x - 0.5) < 1e-9);
  assert.ok(Math.abs(mapped[0].y - 0.25) < 1e-9);
});

test("measureImageStats: flat dark image is dark and soft, checkerboard is sharp", () => {
  const dark = measureImageStats(flatImage(16, 16, [10, 10, 10]), 16, 16);
  assert.ok(dark.meanLuma < COACH.minMeanLuma);
  assert.ok(dark.laplacianVariance < COACH.minLaplacianVariance);
  const sharp = measureImageStats(checkerImage(16, 16), 16, 16);
  assert.ok(sharp.laplacianVariance > COACH.minLaplacianVariance);
  assert.equal(sharp.pixelsMeasured, 256);
});

test("measureFace computes box, centring, roll and edge clipping", () => {
  const centred = measureFace(syntheticLandmarks(0.5, 0.45, 0.3));
  assert.ok(Math.abs(centred.widthFraction - 0.3) < 0.05);
  assert.ok(Math.abs(centred.dx) < 0.02);
  assert.ok(Math.abs(centred.dy) < 0.02);
  assert.ok(Math.abs(centred.rollDeg) < 1e-6);
  assert.equal(centred.clipped, false);
  const edge = measureFace(syntheticLandmarks(0.1, 0.45, 0.3));
  assert.equal(edge.clipped, true);
});

test("coach: good framing produces exactly one positive tip", () => {
  const tips = coach({
    facePresent: true,
    facePresence: 0.99,
    face: measureFace(syntheticLandmarks(0.5, 0.45, 0.35)),
    image: { meanLuma: 128, clippedDarkFraction: 0, clippedBrightFraction: 0, laplacianVariance: 200 },
  });
  assert.equal(tips.length, 1);
  assert.equal(tips[0].id, "good_framing");
  assert.equal(tips[0].tone, "ok");
});

test("coach: no face never invents framing advice", () => {
  const tips = coach({ facePresent: false, facePresence: 0.1, face: null, image: null });
  assert.deepEqual(
    tips.map((t) => t.id),
    ["no_face"],
  );
});

test("coach: each measured failure maps to its own actionable tip", () => {
  const okImage = { meanLuma: 128, clippedDarkFraction: 0, clippedBrightFraction: 0, laplacianVariance: 200 };
  const ids = (face, image = okImage) =>
    coach({ facePresent: true, facePresence: 0.99, face, image }).map((t) => t.id);

  assert.deepEqual(ids(measureFace(syntheticLandmarks(0.5, 0.45, 0.1))), ["move_closer"]);
  assert.deepEqual(ids(measureFace(syntheticLandmarks(0.5, 0.5, 0.88))), ["step_back"]);
  assert.deepEqual(ids(measureFace(syntheticLandmarks(0.5, 0.8, 0.3))), ["center_subject"]);
  assert.ok(ids(measureFace(syntheticLandmarks(0.1, 0.45, 0.3))).includes("whole_face"));
  assert.ok(ids(measureFace(syntheticLandmarks(0.5, 0.45, 0.95))).includes("whole_face"));
  assert.deepEqual(
    ids(measureFace(syntheticLandmarks(0.5, 0.45, 0.35)), { ...okImage, meanLuma: 25 }),
    ["lighting_dark"],
  );
  assert.deepEqual(
    ids(measureFace(syntheticLandmarks(0.5, 0.45, 0.35)), { ...okImage, meanLuma: 230 }),
    ["lighting_bright"],
  );
  assert.deepEqual(
    ids(measureFace(syntheticLandmarks(0.5, 0.45, 0.35)), { ...okImage, laplacianVariance: 5 }),
    ["hold_still"],
  );
});

test("coach: a tilted face is reported as unlevel", () => {
  const lm = syntheticLandmarks(0.5, 0.45, 0.35);
  lm[33] = { x: 0.4, y: 0.40, z: 0 };
  lm[362] = { x: 0.6, y: 0.46, z: 0 }; // ~17 degrees roll
  const face = measureFace(lm);
  assert.ok(Math.abs(face.rollDeg) > COACH.maxRollDeg);
  const tips = coach({
    facePresent: true,
    facePresence: 0.99,
    face,
    image: { meanLuma: 128, clippedDarkFraction: 0, clippedBrightFraction: 0, laplacianVariance: 200 },
  });
  assert.ok(tips.some((t) => t.id === "level"));
});

test("fitRect letterboxes contain-mode images", () => {
  const rect = fitRect(300, 400, 1000, 500);
  assert.equal(rect.width, 300);
  assert.equal(rect.height, 150);
  assert.equal(rect.x, 0);
  assert.equal(rect.y, 125);
  assert.deepEqual(fitRect(0, 10, 10, 10), { x: 0, y: 0, width: 0, height: 0 });
});
