// EdgeFlow FaceMesh example app.
//
// Tiny React Native / Expo screen that streams camera frames through iOS Vision
// (face detection + square face crop) into the real pretrained MediaPipe Face
// Mesh (468 3D landmarks) via the `@edgeflow/react-native` facade, and draws the
// landmark mesh over the live preview.
// All runtime policy lives in the EdgeFlow core; the app only supplies the
// 192x192 RGB crop and maps the copied Float32Array landmarks back to the view.
import React, { useEffect, useRef, useState } from "react";
import { CameraView, useCameraPermissions } from "expo-camera";
import { Pressable, SafeAreaView, ScrollView, StyleSheet, Text, View } from "react-native";
import Svg, { Circle, Path } from "react-native-svg";
import { createEdgeFlow } from "@edgeflow/react-native";
import { createEdgeFlowNativeModule, preprocessImageBase64 } from "./edgeflowNative";

// Face mesh contract (see docs/examples/face-mesh.md):
//   input  [1, 3, 192, 192] float32, RGB in [0, 1]
//   output [1, 1405] float32 = 468 * (x, y, z) landmarks + face-presence probability
const INPUT_ELEMENTS = 1 * 3 * 192 * 192;
const LANDMARK_COUNT = 468;
const MODEL_NAME = "facemesh.pte"; // staged into assets/models by scripts/prepare-model.sh
const FRAME_GAP_MS = 80;

// MediaPipe canonical face mesh contours (landmark index rings).
const CONTOURS = [
  { closed: true, indices: [10, 338, 297, 332, 284, 251, 389, 356, 454, 323, 361, 288, 397, 365, 379, 378, 400, 377, 152, 148, 176, 149, 150, 136, 172, 58, 132, 93, 234, 127, 162, 21, 54, 103, 67, 109] },
  { closed: true, indices: [33, 7, 163, 144, 145, 153, 154, 155, 133, 173, 157, 158, 159, 160, 161, 246] },
  { closed: true, indices: [263, 249, 390, 373, 374, 380, 381, 382, 362, 398, 384, 385, 386, 387, 388, 466] },
  { closed: false, indices: [70, 63, 105, 66, 107, 55, 65, 52, 53, 46] },
  { closed: false, indices: [300, 293, 334, 296, 336, 285, 295, 282, 283, 276] },
  { closed: true, indices: [61, 146, 91, 181, 84, 17, 314, 405, 321, 375, 291, 409, 270, 269, 267, 0, 37, 39, 40, 185] },
  { closed: true, indices: [78, 95, 88, 178, 87, 14, 317, 402, 318, 324, 308, 415, 310, 311, 312, 13, 82, 81, 80, 191] },
  { closed: false, indices: [168, 6, 197, 195, 5, 4, 1, 19, 94] },
  { closed: false, indices: [98, 97, 2, 326, 327] },
];

function sleep(ms) {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

// Maps the 468 landmarks (192-crop pixels) to view coordinates, accounting for
// the Vision crop rect, the orientation-normalized image, aspect-fill display
// and the mirrored front-camera preview.
function mapLandmarks(output, meta, view, mirror) {
  const scale = Math.max(view.width / meta.imageWidth, view.height / meta.imageHeight);
  const offsetX = (view.width - meta.imageWidth * scale) / 2;
  const offsetY = (view.height - meta.imageHeight * scale) / 2;
  const points = [];
  for (let index = 0; index < LANDMARK_COUNT; index += 1) {
    const cropX = output[index * 3];
    const cropY = output[index * 3 + 1];
    const imageX = meta.cropX + (cropX / 192) * meta.side;
    const imageY = meta.cropY + (cropY / 192) * meta.side;
    let x = offsetX + imageX * scale;
    const y = offsetY + imageY * scale;
    if (mirror) x = view.width - x;
    points.push({ x, y });
  }
  return points;
}

function contourPath(points, contour) {
  let d = "";
  let first = null;
  for (let i = 0; i < contour.indices.length; i += 1) {
    const point = points[contour.indices[i]];
    if (!point) continue;
    if (first === null) first = point;
    d += `${d.length === 0 ? "M" : "L"}${point.x.toFixed(1)} ${point.y.toFixed(1)} `;
  }
  if (contour.closed && first !== null) {
    // Close with an explicit line: RN SVG's path parser rejects a bare "Z"
    // after trailing whitespace (UnexpectedData: Z in RNSVGPathParser).
    d += `L${first.x.toFixed(1)} ${first.y.toFixed(1)}`;
  }
  return d;
}

export default function App() {
  const cameraRef = useRef(null);
  const streamingRef = useRef(false);
  const autoStartedRef = useRef(false);
  const viewRef = useRef({ width: 300, height: 300 });
  const [permission, requestPermission] = useCameraPermissions();
  const [status, setStatus] = useState("Idle");
  const [detail, setDetail] = useState("Point the front camera at a face, then start the filter.");
  const [cameraReady, setCameraReady] = useState(false);
  const [scanning, setScanning] = useState(false);
  const [presence, setPresence] = useState(0);
  const [points, setPoints] = useState([]);
  const [view, setView] = useState({ width: 300, height: 300 });

  async function startFilter() {
    if (!cameraRef.current || !cameraReady) {
      setStatus("Waiting for camera...");
      return;
    }
    streamingRef.current = true;
    setScanning(true);
    setDetail("");
    let engine = null;
    let predictor = null;
    let frames = 0;
    try {
      const edgeflow = createEdgeFlow(createEdgeFlowNativeModule());
      if (!edgeflow.available) {
        setStatus("Native module unavailable");
        setDetail(edgeflow.loadError ?? "EdgeFlow native module is missing");
        return;
      }

      setStatus("Creating engine...");
      engine = await edgeflow.createEngine({ maxSessions: 2, storageRoot: "models" });
      setStatus("Loading facemesh.pte...");
      predictor = await engine.createPredictor(MODEL_NAME);

      const inputSpec = await predictor.inputSpec();
      const outputSpec = await predictor.outputSpec();
      const expectedInput = INPUT_ELEMENTS * Float32Array.BYTES_PER_ELEMENT;
      const expectedOutput = (LANDMARK_COUNT * 3 + 1) * Float32Array.BYTES_PER_ELEMENT;
      if (inputSpec.dataSize !== expectedInput || outputSpec.dataSize !== expectedOutput) {
        throw new Error(
          `contract mismatch: input ${inputSpec.dataSize} B, output ${outputSpec.dataSize} B`,
        );
      }

      while (streamingRef.current) {
        const startedAt = Date.now();
        const photo = await cameraRef.current.takePictureAsync({
          base64: true,
          quality: 0.25,
          skipProcessing: false,
        });
        if (!photo || !photo.base64) {
          throw new Error("camera returned no image data");
        }
        const { input, meta } = await preprocessImageBase64(photo.base64);
        const output = await predictor.predict(input);
        const facePresence = output[LANDMARK_COUNT * 3];
        const mapped = mapLandmarks(output, meta, viewRef.current, true);
        frames += 1;
        const elapsed = Date.now() - startedAt;
        setPresence(facePresence);
        setPoints(mapped);
        setStatus(
          `${meta.faceDetected ? "Vision face" : "Vision: no face"} · mesh ${facePresence.toFixed(3)} · frame ${frames} · ${elapsed} ms`,
        );
        setDetail(
          [
            `${meta.faceDetected ? "Vision face box → square crop" : "No face box (centre fallback)"} · crop ${Math.round(meta.side)} px`,
            `${LANDMARK_COUNT} landmarks (${output.length} float32 values)`,
            `face presence probability = ${facePresence.toFixed(4)}`,
          ].join("\n"),
        );
        await sleep(FRAME_GAP_MS);
      }
      setStatus(`Stopped after ${frames} frames`);
    } catch (error) {
      streamingRef.current = false;
      setStatus("Error");
      const name = error && error.statusName ? error.statusName : "failure";
      const statusCode = error && typeof error.status === "number" ? `[${error.status}] ` : "";
      const message =
        error && error.message
          ? error.message
          : error && error.code
            ? `code ${error.code}`
            : String(error);
      setDetail(`${statusCode}${name}: ${message}`);
    } finally {
      if (predictor) {
        await predictor.close().catch(() => {});
      }
      if (engine) {
        await engine.close().catch(() => {});
      }
      setScanning(false);
    }
  }

  function stopFilter() {
    streamingRef.current = false;
  }

  const cameraGranted = permission?.granted === true;

  useEffect(() => {
    if (cameraGranted && cameraReady && !autoStartedRef.current) {
      autoStartedRef.current = true;
      startFilter();
    }
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [cameraGranted, cameraReady]);

  const meshColor = presence >= 0.5 ? "#35d07f" : "#f0883e";

  return (
    <SafeAreaView style={styles.safe}>
      <ScrollView contentContainerStyle={styles.container}>
        <Text style={styles.title}>EdgeFlow FaceMesh</Text>
        <Text style={styles.subtitle}>
          Vision face crop → MediaPipe Face Mesh · 468 landmarks · ExecuTorch .pte
        </Text>

        {cameraGranted ? (
          <View
            style={styles.cameraBox}
            onLayout={(event) => {
              const { width, height } = event.nativeEvent.layout;
              viewRef.current = { width, height };
              setView({ width, height });
            }}
          >
            <CameraView
              ref={cameraRef}
              style={styles.camera}
              facing="front"
              onCameraReady={() => setCameraReady(true)}
            />
            <Svg
              pointerEvents="none"
              style={styles.overlay}
              width={view.width}
              height={view.height}
            >
              {CONTOURS.map((contour, index) => (
                <Path
                  key={`c${index}`}
                  d={contourPath(points, contour)}
                  stroke={meshColor}
                  strokeWidth={1.4}
                  fill="none"
                />
              ))}
              {points.map((point, index) =>
                index % 2 === 0 ? (
                  <Circle key={`p${index}`} cx={point.x} cy={point.y} r={1.1} fill={meshColor} />
                ) : null,
              )}
            </Svg>
          </View>
        ) : (
          <Pressable
            accessibilityRole="button"
            onPress={requestPermission}
            style={({ pressed }) => [styles.button, pressed && styles.buttonPressed]}
          >
            <Text style={styles.buttonText}>Allow camera access</Text>
          </Pressable>
        )}

        <Pressable
          accessibilityRole="button"
          disabled={!cameraGranted || !cameraReady}
          onPress={scanning ? stopFilter : startFilter}
          style={({ pressed }) => [
            styles.button,
            (pressed || !cameraGranted || !cameraReady) && styles.buttonPressed,
            scanning && styles.buttonStop,
          ]}
        >
          <Text style={styles.buttonText}>{scanning ? "Stop filter" : "Start face mesh filter"}</Text>
        </Pressable>

        <Text style={styles.status}>Status: {status}</Text>
        <View style={styles.card}>
          <Text style={styles.detail}>{detail}</Text>
        </View>

        <Text style={styles.hint}>
          Loop on device: frame → iOS Vision face box (25 % margin square crop) → 192×192 RGB →
          @edgeflow/react-native → EdgeFlow native module → EdgeFlow C ABI → ExecuTorch 1.5.0 iOS
          runtime → 468 landmarks mapped back over the preview. Model: assets/models/{MODEL_NAME}.
        </Text>
      </ScrollView>
    </SafeAreaView>
  );
}

const styles = StyleSheet.create({
  safe: { flex: 1, backgroundColor: "#0f1419" },
  container: { padding: 24, gap: 14 },
  title: { color: "#f2f5f7", fontSize: 26, fontWeight: "700" },
  subtitle: { color: "#9fb3c8", fontSize: 14 },
  cameraBox: {
    borderRadius: 14,
    height: 300,
    overflow: "hidden",
    backgroundColor: "#161b22",
    borderColor: "#2d333b",
    borderWidth: 1,
  },
  camera: { flex: 1 },
  overlay: { ...StyleSheet.absoluteFillObject },
  button: {
    backgroundColor: "#2f81f7",
    borderRadius: 10,
    paddingVertical: 14,
    alignItems: "center",
  },
  buttonPressed: { opacity: 0.65 },
  buttonStop: { backgroundColor: "#d9534f" },
  buttonText: { color: "#ffffff", fontSize: 16, fontWeight: "600" },
  status: { color: "#f2f5f7", fontSize: 15, fontWeight: "600" },
  card: {
    backgroundColor: "#161b22",
    borderColor: "#2d333b",
    borderRadius: 10,
    borderWidth: 1,
    padding: 16,
  },
  detail: { color: "#d8dee4", fontFamily: "Menlo", fontSize: 13, lineHeight: 20 },
  hint: { color: "#7d8590", fontSize: 12, lineHeight: 18 },
});
