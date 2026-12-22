// EdgeFlow FaceMesh example app — native live pipeline.
//
// The camera, face detection (Apple Vision), EdgeFlow inference (public ef_*
// C ABI on ExecuTorch 1.5.0) and the mesh overlay all run inside the native
// EdgeFlowCameraView (AVCaptureSession 30 fps, no per-frame JS bridge). React
// Native only hosts the view and handles the camera permission prompt.
import React, { useEffect, useState } from "react";
import { useCameraPermissions } from "expo-camera";
import { createEdgeFlow } from "@edgeflow/react-native";
import { createEdgeFlowNativeModule, preprocessImageBase64 } from "./edgeflowNative";
import { SAMPLE_IMAGE_BASE64 } from "./sample-image";
import {
  NativeModules,
  Pressable,
  SafeAreaView,
  ScrollView,
  StyleSheet,
  Text,
  View,
  requireNativeComponent,
} from "react-native";

const EdgeFlowCameraView = requireNativeComponent("EdgeFlowCameraView");

export default function App() {
  const [permission, requestPermission] = useCameraPermissions();
  const [probe, setProbe] = useState({ state: "running", detail: "loading bundled facemesh.pte on device..." });
  const [live, setLive] = useState(null);
  const [cameraOn, setCameraOn] = useState(true);
  const granted = permission?.granted === true;

  useEffect(() => {
    const timer = setInterval(async () => {
      try {
        if (NativeModules.EdgeFlow?.getLiveStats) {
          const stats = await NativeModules.EdgeFlow.getLiveStats();
          setLive(stats);
          if (stats && stats.processedFrames > 0) {
            console.log("EDGEFLOW_LIVE_STATS " + JSON.stringify(stats));
          }
        }
      } catch (_) {}
    }, 1000);
    return () => clearInterval(timer);
  }, []);

  // M11 prototype pause/resume check: one automatic 3 s pause 20 s after the
  // camera starts, with metrics snapshots before/during/after; the button below
  // is also available for manual checks.
  useEffect(() => {
    if (!granted) return undefined;
    let cancelled = false;
    const pauseTimer = setTimeout(async () => {
      try {
        const before = await NativeModules.EdgeFlow?.getLiveStats?.();
        console.log("EDGEFLOW_PAUSE_BEGIN " + JSON.stringify(before));
        if (cancelled) return;
        setCameraOn(false);
        await new Promise((r) => setTimeout(r, 1500));
        const during = await NativeModules.EdgeFlow?.getLiveStats?.();
        console.log("EDGEFLOW_PAUSE_DURING " + JSON.stringify(during));
        await new Promise((r) => setTimeout(r, 1500));
        setCameraOn(true);
        await new Promise((r) => setTimeout(r, 3000));
        const after = await NativeModules.EdgeFlow?.getLiveStats?.();
        console.log("EDGEFLOW_PAUSE_RESUME " + JSON.stringify(after));
      } catch (error) {
        console.log("EDGEFLOW_PAUSE_ERROR " + String(error?.message || error));
      }
    }, 20000);
    return () => { cancelled = true; clearTimeout(pauseTimer); };
  }, [granted]);

  useEffect(() => {
    let cancelled = false;
    (async () => {
      try {
        const nativeModule = createEdgeFlowNativeModule();
        if (!nativeModule) throw new Error("EdgeFlow native module unavailable");
        const edgeflow = createEdgeFlow(nativeModule);
        const engine = await edgeflow.createEngine({ maxSessions: 1, storageRoot: "models" });
        try {
          const predictor = await engine.createPredictor("facemesh.pte");
          try {
            await predictor.warm();
            const prep = await preprocessImageBase64(SAMPLE_IMAGE_BASE64);
            const start = Date.now();
            const out = await predictor.predict(prep.input);
            const ms = Date.now() - start;
            const presence = out[1404];
            const landmarks = 1405 === out.length ? 468 : 0;
            const summary = {
              createPredictor: "ok",
              inputShape: "[1,3,192,192] f32",
              outputFloats: out.length,
              landmarks,
              presence,
              landmark1: { x: out[0], y: out[1], z: out[2] },
              inferenceMs: ms,
              image: "synthetic sample-face.png",
              faceDetected: prep.meta.faceDetected,
            };
            console.log("EDGEFLOW_RUNTIME_PROBE " + JSON.stringify(summary));
            if (!cancelled) {
              setProbe({
                state: "ok",
                detail: `createPredictor OK · warm OK · infer ${ms} ms · out ${out.length} floats · 468 landmarks=${landmarks} · presence ${presence.toFixed(4)} · landmark#1 (${out[0].toFixed(2)}, ${out[1].toFixed(2)}, ${out[2].toFixed(2)})`,
              });
            }
          } finally { await predictor.close(); }
        } finally { await engine.close(); }
      } catch (error) {
        console.log("EDGEFLOW_RUNTIME_PROBE_ERROR " + JSON.stringify({ message: String(error?.message || error), code: error?.code }));
        if (!cancelled) setProbe({ state: "error", detail: `${error?.code ?? "error"}: ${error?.message || error}` });
      }
    })();
    return () => { cancelled = true; };
  }, []);

  return (
    <SafeAreaView style={styles.safe}>
      <ScrollView contentContainerStyle={styles.container}>
        <Text style={styles.title}>EdgeFlow FaceMesh</Text>
        <Text style={styles.subtitle}>
          Native live pipeline · AVCaptureSession 30 fps → Vision crop → EdgeFlow → ExecuTorch 1.5.0
        </Text>

        {granted ? (
          <View style={styles.cameraBox}>
            {cameraOn ? (
              <EdgeFlowCameraView style={styles.camera} />
            ) : (
              <View style={styles.cameraPaused}>
                <Text style={styles.probeDetail}>camera paused — frames stopped, inference idle</Text>
              </View>
            )}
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

        {granted && (
          <Pressable
            accessibilityRole="button"
            onPress={() => setCameraOn((on) => !on)}
            style={({ pressed }) => [styles.button, pressed && styles.buttonPressed]}
          >
            <Text style={styles.buttonText}>{cameraOn ? "Pause camera (resume manually)" : "Resume camera"}</Text>
          </Pressable>
        )}

        <View style={styles.card}>
          <Text style={styles.probeTitle}>Step 1 · model runtime probe (sample image)</Text>
          <Text style={probe.state === "ok" ? styles.probeOk : styles.probeDetail}>{probe.detail}</Text>
        </View>

        <View style={styles.card}>
          <Text style={styles.probeTitle}>Step 2 · bounded live-frame metrics</Text>
          {live == null ? (
            <Text style={styles.probeDetail}>waiting for live camera frames...</Text>
          ) : (
            <Text style={styles.probeOk}>
              q{live.queueCapacity} latest-only (high-water {live.queueHighWater}) · cam {live.cameraFps.toFixed(1)} fps · infer {live.inferFps.toFixed(1)} fps{"\n"}
              infer {live.inferMs.toFixed(0)} ms (p50 {live.inferP50Ms.toFixed(0)} / p95 {live.inferP95Ms.toFixed(0)}) · e2e p50 {live.e2eP50Ms.toFixed(0)} / p95 {live.e2eP95Ms.toFixed(0)} ms{"\n"}
              processed {live.processedFrames}/{live.cameraFrames} · drops {live.queueDrops} · stale {live.staleResults} (> {live.staleThresholdMs} ms) · errors {live.predictErrors}{"\n"}
              result seq {live.lastResultSeq} · capture ts {live.lastCaptureTimestampMs.toFixed(0)} ms · age {live.lastAgeMs.toFixed(0)} ms · footprint {live.footprintMB.toFixed(0)} MB
            </Text>
          )}
        </View>

        <View style={styles.card}>
          <Text style={styles.detail}>
            Everything per frame runs natively — no JPEG, no base64, no JS bridge:{"\n"}
            camera frame → Apple Vision face box → square crop 192×192 RGB → EdgeFlow ef_* C ABI →
            ExecuTorch 1.5.0 (facemesh.pte) → 468 landmarks → native CAShapeLayer mesh overlay.{"\n\n"}
            The HUD on the video shows live fps, mesh presence probability, Vision face status and
            crop size. Front preview is mirrored to match the overlay.
          </Text>
        </View>

        <Text style={styles.hint}>
          Model: assets/models/facemesh.pte — MediaPipe Face Mesh 468 landmarks wrapped as [1,1405].
          Stop/Start behaviour follows the view lifecycle (leaving the app stops the session).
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
    height: 420,
    overflow: "hidden",
    backgroundColor: "#000000",
    borderColor: "#2d333b",
    borderWidth: 1,
  },
  camera: { flex: 1 },
  cameraPaused: { flex: 1, alignItems: "center", justifyContent: "center", padding: 16 },
  button: {
    backgroundColor: "#2f81f7",
    borderRadius: 10,
    paddingVertical: 14,
    alignItems: "center",
  },
  buttonPressed: { opacity: 0.65 },
  buttonText: { color: "#ffffff", fontSize: 16, fontWeight: "600" },
  card: {
    backgroundColor: "#161b22",
    borderColor: "#2d333b",
    borderRadius: 10,
    borderWidth: 1,
    padding: 16,
  },
  probeTitle: { color: "#f2f5f7", fontSize: 14, fontWeight: "700", marginBottom: 6 },
  probeOk: { color: "#68d391", fontSize: 12, lineHeight: 18 },
  probeDetail: { color: "#f6c85f", fontSize: 12, lineHeight: 18 },
  detail: { color: "#d8dee4", fontSize: 13, lineHeight: 20 },
  hint: { color: "#7d8590", fontSize: 12, lineHeight: 18 },
});
