// EdgeFlow FaceMesh example app — native live pipeline.
//
// The camera, face detection (Apple Vision), EdgeFlow inference (public ef_*
// C ABI on ExecuTorch 1.5.0) and the mesh overlay all run inside the native
// EdgeFlowCameraView (AVCaptureSession 30 fps, no per-frame JS bridge). React
// Native only hosts the view and handles the camera permission prompt.
import React from "react";
import { useCameraPermissions } from "expo-camera";
import {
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
  const granted = permission?.granted === true;

  return (
    <SafeAreaView style={styles.safe}>
      <ScrollView contentContainerStyle={styles.container}>
        <Text style={styles.title}>EdgeFlow FaceMesh</Text>
        <Text style={styles.subtitle}>
          Native live pipeline · AVCaptureSession 30 fps → Vision crop → EdgeFlow → ExecuTorch 1.5.0
        </Text>

        {granted ? (
          <View style={styles.cameraBox}>
            <EdgeFlowCameraView style={styles.camera} />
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
  detail: { color: "#d8dee4", fontSize: 13, lineHeight: 20 },
  hint: { color: "#7d8590", fontSize: 12, lineHeight: 18 },
});
