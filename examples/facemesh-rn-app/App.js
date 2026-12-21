// EdgeFlow FaceMesh example app.
//
// Tiny React Native / Expo screen that runs the real pretrained MediaPipe Face
// Mesh model (468 3D landmarks) through the `@edgeflow/react-native` facade.
// It is deliberately minimal: one button, one status line, one result block.
// All runtime policy lives in the EdgeFlow core; the app only supplies an
// input crop and displays the copied Float32Array result.
import React, { useCallback, useEffect, useState } from "react";
import { Pressable, SafeAreaView, ScrollView, StyleSheet, Text, View } from "react-native";
import { createEdgeFlow } from "@edgeflow/react-native";
import { createEdgeFlowNativeModule } from "./edgeflowNative";

// Face mesh contract (see docs/examples/face-mesh.md):
//   input  [1, 3, 192, 192] float32, RGB in [0, 1]
//   output [1, 1405] float32 = 468 * (x, y, z) landmarks + face-presence probability
const INPUT_ELEMENTS = 1 * 3 * 192 * 192;
const LANDMARK_COUNT = 468;
const MODEL_NAME = "facemesh.pte"; // staged into assets/models by scripts/prepare-model.sh

// Deterministic mid-gray crop so repeated runs compare on device.
function makeInputImage() {
  const input = new Float32Array(INPUT_ELEMENTS);
  input.fill(0.5);
  return input;
}

export default function App() {
  const [status, setStatus] = useState("Idle");
  const [detail, setDetail] = useState(
    "Runs the pretrained MediaPipe Face Mesh (468 landmarks) through EdgeFlow.",
  );
  const [busy, setBusy] = useState(false);

  const runFaceMesh = useCallback(async () => {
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
      const output = await predictor.predict(makeInputImage());
      const base = 1 * 3; // landmark #1 (x, y, z)
      const presence = output[LANDMARK_COUNT * 3];
      setStatus("Done");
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
      const message = error && error.message ? error.message : String(error);
      setDetail(`${name}: ${message}`);
    } finally {
      if (predictor) {
        await predictor.close().catch(() => {});
      }
      if (engine) {
        await engine.close().catch(() => {});
      }
      setBusy(false);
    }
  }, []);

  // Run once on launch so the device screen shows the model result without a tap.
  useEffect(() => {
    runFaceMesh();
  }, [runFaceMesh]);

  return (
    <SafeAreaView style={styles.safe}>
      <ScrollView contentContainerStyle={styles.container}>
        <Text style={styles.title}>EdgeFlow FaceMesh</Text>
        <Text style={styles.subtitle}>
          Pretrained MediaPipe Face Mesh · 468 landmarks · ExecuTorch .pte
        </Text>

        <Pressable
          accessibilityRole="button"
          disabled={busy}
          onPress={runFaceMesh}
          style={({ pressed }) => [styles.button, (pressed || busy) && styles.buttonPressed]}
        >
          <Text style={styles.buttonText}>{busy ? "Running..." : "Run face mesh"}</Text>
        </Pressable>

        <Text style={styles.status}>Status: {status}</Text>
        <View style={styles.card}>
          <Text style={styles.detail}>{detail}</Text>
        </View>

        <Text style={styles.hint}>
          Model: assets/models/{MODEL_NAME}. Requires a custom Expo development build with the
          EdgeFlow native module and the ExecuTorch mobile runtime; Expo Go cannot load it.
        </Text>
      </ScrollView>
    </SafeAreaView>
  );
}

const styles = StyleSheet.create({
  safe: { flex: 1, backgroundColor: "#0f1419" },
  container: { padding: 24, gap: 16 },
  title: { color: "#f2f5f7", fontSize: 26, fontWeight: "700" },
  subtitle: { color: "#9fb3c8", fontSize: 14 },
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
