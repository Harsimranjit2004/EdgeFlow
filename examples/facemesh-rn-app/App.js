// EdgeFlow FaceMesh example app.
//
// Tiny React Native / Expo screen that captures a camera frame and runs the
// real pretrained MediaPipe Face Mesh (468 3D landmarks) through the
// `@edgeflow/react-native` facade on device.
// All runtime policy lives in the EdgeFlow core; the app only supplies the
// centre-cropped 192x192 RGB input and displays the copied Float32Array result.
import React, { useRef, useState } from "react";
import { CameraView, useCameraPermissions } from "expo-camera";
import { Pressable, SafeAreaView, ScrollView, StyleSheet, Text, View } from "react-native";
import { createEdgeFlow } from "@edgeflow/react-native";
import { createEdgeFlowNativeModule, preprocessImageBase64 } from "./edgeflowNative";

// Face mesh contract (see docs/examples/face-mesh.md):
//   input  [1, 3, 192, 192] float32, RGB in [0, 1]
//   output [1, 1405] float32 = 468 * (x, y, z) landmarks + face-presence probability
const INPUT_ELEMENTS = 1 * 3 * 192 * 192;
const LANDMARK_COUNT = 468;
const MODEL_NAME = "facemesh.pte"; // staged into assets/models by scripts/prepare-model.sh

export default function App() {
  const cameraRef = useRef(null);
  const [permission, requestPermission] = useCameraPermissions();
  const [status, setStatus] = useState("Idle");
  const [detail, setDetail] = useState(
    "Point the front camera at a face (centred, filling the preview), then capture.",
  );
  const [busy, setBusy] = useState(false);

  async function captureAndRunFaceMesh() {
    if (!cameraRef.current) {
      setStatus("Camera not ready");
      return;
    }
    setBusy(true);
    setDetail("");
    let engine = null;
    let predictor = null;
    try {
      const edgeflow = createEdgeFlow(createEdgeFlowNativeModule());
      if (!edgeflow.available) {
        setStatus("Native module unavailable");
        setDetail(edgeflow.loadError ?? "EdgeFlow native module is missing");
        return;
      }

      setStatus("Capturing frame...");
      const photo = await cameraRef.current.takePictureAsync({
        base64: true,
        quality: 0.55,
        skipProcessing: false,
      });
      if (!photo || !photo.base64) {
        throw new Error("camera returned no image data");
      }

      setStatus("Preprocessing 192x192 crop...");
      const input = await preprocessImageBase64(photo.base64);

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

      setStatus("Running face mesh...");
      const output = await predictor.predict(input);
      const base = 1 * 3; // landmark #1 (x, y, z)
      const presence = output[LANDMARK_COUNT * 3];
      setStatus(presence >= 0.5 ? "Done — face detected" : "Done — no face detected");
      setDetail(
        [
          `${LANDMARK_COUNT} landmarks (${output.length} float32 values)`,
          `landmark #1  x=${output[base].toFixed(2)}  y=${output[base + 1].toFixed(2)}  z=${output[base + 2].toFixed(2)}`,
          `face presence probability = ${presence.toFixed(4)}`,
        ].join("\n"),
      );
    } catch (error) {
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
      setBusy(false);
    }
  }

  const cameraGranted = permission?.granted === true;

  return (
    <SafeAreaView style={styles.safe}>
      <ScrollView contentContainerStyle={styles.container}>
        <Text style={styles.title}>EdgeFlow FaceMesh</Text>
        <Text style={styles.subtitle}>
          Pretrained MediaPipe Face Mesh · 468 landmarks · ExecuTorch .pte
        </Text>

        {cameraGranted ? (
          <View style={styles.cameraBox}>
            <CameraView ref={cameraRef} style={styles.camera} facing="front" />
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
          disabled={busy || !cameraGranted}
          onPress={captureAndRunFaceMesh}
          style={({ pressed }) => [
            styles.button,
            (pressed || busy || !cameraGranted) && styles.buttonPressed,
          ]}
        >
          <Text style={styles.buttonText}>
            {busy ? "Running..." : "Capture & run face mesh"}
          </Text>
        </Pressable>

        <Text style={styles.status}>Status: {status}</Text>
        <View style={styles.card}>
          <Text style={styles.detail}>{detail}</Text>
        </View>

        <Text style={styles.hint}>
          Captured frame is centre-cropped to 192×192 RGB and run on-device: @edgeflow/react-native →
          EdgeFlow native module → EdgeFlow C ABI → ExecuTorch 1.5.0 iOS runtime. Keep the face
          centred and filling the preview (no face detector sits in front of the mesh yet). Model:
          assets/models/{MODEL_NAME}.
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
  button: {
    backgroundColor: "#2f81f7",
    borderRadius: 10,
    paddingVertical: 14,
    alignItems: "center",
  },
  buttonPressed: { opacity: 0.65 },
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
