// Renders FaceMesh-driven effects over a still photo using plain React Native views.
// Landmarks are photo-normalised (0..1); `rect` is the letterboxed image rect in the
// container, so the same overlay works for any aspect ratio. No JS frame loop: this
// draws once per analysis result.
import React from "react";
import { StyleSheet, View } from "react-native";

export type FaceEffectId = "none" | "mesh" | "glasses" | "hat" | "paint" | "neon";

export const FACE_EFFECTS: { id: FaceEffectId; label: string; hint: string }[] = [
  { id: "none", label: "Original", hint: "No effect; shows the photo as-is" },
  { id: "glasses", label: "Glasses", hint: "Sunglasses placed on the eyes from landmarks" },
  { id: "hat", label: "Hat", hint: "A party hat anchored to the top of the face" },
  { id: "paint", label: "Face Paint", hint: "A soft tint over the face oval" },
  { id: "neon", label: "Neon", hint: "A glowing outline around the face" },
];

export interface OverlayRect {
  x: number;
  y: number;
  width: number;
  height: number;
}

interface Point {
  x: number;
  y: number;
}

interface Props {
  landmarks: { x: number; y: number; z: number }[] | null;
  rect: OverlayRect;
  effect: FaceEffectId;
  showMesh?: boolean;
  opacity?: number;
}

const FACE_OVAL = [10, 338, 297, 332, 284, 251, 389, 356, 454, 323, 361, 288, 397, 365, 379, 378, 400, 377, 152, 148, 176, 149, 150, 136, 172, 58, 132, 93, 234, 127, 162, 21, 54, 103, 67, 109];
const LEFT_EYE = [33, 7, 163, 144, 145, 153, 154, 155, 133, 173, 157, 158, 159, 160, 161, 246];
const RIGHT_EYE = [263, 249, 390, 373, 374, 380, 381, 382, 362, 398, 384, 385, 386, 387, 388, 466];
const LIPS_OUTER = [61, 146, 91, 181, 84, 17, 314, 405, 321, 375, 291, 409, 270, 269, 267, 0, 37, 39, 40, 185];
const LIPS_INNER = [78, 95, 88, 178, 87, 14, 317, 402, 318, 324, 308, 415, 310, 311, 312, 13, 82, 81, 80, 191];
const NOSE = [168, 6, 197, 195, 5, 4, 1, 19, 94, 2, 98, 97, 326, 327];

function uniqueContourIndices(): number[] {
  const seen = new Set<number>();
  for (const list of [FACE_OVAL, LEFT_EYE, RIGHT_EYE, LIPS_OUTER, LIPS_INNER, NOSE]) {
    for (const index of list) seen.add(index);
  }
  return Array.from(seen);
}

const MESH_INDICES = uniqueContourIndices();

export function FaceEffectOverlay({ landmarks, rect, effect, showMesh = false, opacity = 1 }: Props) {
  if (!landmarks || landmarks.length < 468 || rect.width <= 0 || rect.height <= 0) return null;
  const map = (index: number): Point => ({
    x: rect.x + landmarks[index].x * rect.width,
    y: rect.y + landmarks[index].y * rect.height,
  });

  let minX = 1;
  let minY = 1;
  let maxX = 0;
  let maxY = 0;
  for (const point of landmarks) {
    if (point.x < minX) minX = point.x;
    if (point.x > maxX) maxX = point.x;
    if (point.y < minY) minY = point.y;
    if (point.y > maxY) maxY = point.y;
  }
  const box = {
    left: rect.x + minX * rect.width,
    top: rect.y + minY * rect.height,
    width: (maxX - minX) * rect.width,
    height: (maxY - minY) * rect.height,
  };
  const eyeLeftOuter = map(33);
  const eyeLeftInner = map(133);
  const eyeRightOuter = map(362);
  const eyeRightInner = map(263);
  const rollDeg = (Math.atan2(eyeRightOuter.y - eyeLeftOuter.y, eyeRightOuter.x - eyeLeftOuter.x) * 180) / Math.PI;

  return (
    <View pointerEvents="none" style={[StyleSheet.absoluteFill, { opacity }]}>
      {showMesh
        ? MESH_INDICES.map((index) => {
            const point = map(index);
            return (
              <View
                key={`m${index}`}
                style={[styles.meshDot, { left: point.x - 1.5, top: point.y - 1.5 }]}
              />
            );
          })
        : null}

      {effect === "paint" ? (
        <View
          style={[
            styles.oval,
            {
              left: box.left,
              top: box.top,
              width: box.width,
              height: box.height,
              backgroundColor: "rgba(255, 92, 148, 0.30)",
            },
          ]}
        />
      ) : null}

      {effect === "neon" ? (
        <View
          style={[
            styles.oval,
            styles.neon,
            {
              left: box.left,
              top: box.top,
              width: box.width,
              height: box.height,
            },
          ]}
        />
      ) : null}

      {effect === "glasses" ? (
        <>
          {[
            { a: eyeLeftOuter, b: eyeLeftInner, flip: 1 },
            { a: eyeRightInner, b: eyeRightOuter, flip: -1 },
          ].map((lens, i) => {
            const cx = (lens.a.x + lens.b.x) / 2;
            const cy = (lens.a.y + lens.b.y) / 2;
            const width = Math.max(30, Math.hypot(lens.b.x - lens.a.x, lens.b.y - lens.a.y) * 1.55);
            const height = width * 0.62;
            return (
              <View
                key={`lens${i}`}
                style={[
                  styles.lens,
                  {
                    left: cx - width / 2,
                    top: cy - height / 2,
                    width,
                    height,
                    transform: [{ rotate: `${rollDeg}deg` }],
                  },
                ]}
              />
            );
          })}
          <View
            style={[
              styles.bridge,
              {
                left: (eyeLeftInner.x + eyeRightInner.x) / 2 - 10,
                top: (eyeLeftInner.y + eyeRightInner.y) / 2 - 2,
                transform: [{ rotate: `${rollDeg}deg` }],
              },
            ]}
          />
        </>
      ) : null}

      {effect === "hat" ? (
        (() => {
          const top = map(10);
          const left = map(21);
          const right = map(251);
          const width = Math.max(80, Math.hypot(right.x - left.x, right.y - left.y) * 0.95);
          const height = width * 0.78;
          const apexY = top.y - height * 0.82;
          return (
            <>
              <View
                style={[
                  styles.hatCone,
                  {
                    left: top.x - width / 2,
                    top: apexY,
                    borderLeftWidth: width / 2,
                    borderRightWidth: width / 2,
                    borderBottomWidth: height,
                  },
                ]}
              />
              <View
                style={[
                  styles.hatBand,
                  {
                    left: top.x - width * 0.44,
                    top: top.y - 6,
                    width: width * 0.88,
                  },
                ]}
              />
              <View
                style={[
                  styles.hatPom,
                  {
                    left: top.x - 9,
                    top: apexY - 8,
                  },
                ]}
              />
            </>
          );
        })()
      ) : null}
    </View>
  );
}

const styles = StyleSheet.create({
  meshDot: {
    position: "absolute",
    width: 3,
    height: 3,
    borderRadius: 2,
    backgroundColor: "#4fd1a5",
  },
  oval: {
    position: "absolute",
    borderRadius: 999,
  },
  neon: {
    borderWidth: 3,
    borderColor: "#3ff0f0",
    shadowColor: "#3ff0f0",
    shadowOpacity: 0.9,
    shadowRadius: 10,
    shadowOffset: { width: 0, height: 0 },
  },
  lens: {
    position: "absolute",
    borderRadius: 12,
    borderWidth: 3,
    borderColor: "#0e151e",
    backgroundColor: "rgba(20, 32, 48, 0.72)",
  },
  bridge: {
    position: "absolute",
    width: 20,
    height: 4,
    borderRadius: 2,
    backgroundColor: "#0e151e",
  },
  hatCone: {
    position: "absolute",
    width: 0,
    height: 0,
    borderLeftColor: "transparent",
    borderRightColor: "transparent",
    borderBottomColor: "#c2306f",
  },
  hatBand: {
    position: "absolute",
    height: 10,
    borderRadius: 5,
    backgroundColor: "#ffd86b",
  },
  hatPom: {
    position: "absolute",
    width: 18,
    height: 18,
    borderRadius: 9,
    backgroundColor: "#ffd86b",
  },
});
