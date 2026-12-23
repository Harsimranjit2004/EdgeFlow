import React, { useEffect, useState } from "react";
import {
  ActivityIndicator,
  Pressable,
  ScrollView,
  StyleSheet,
  Text,
  View,
  requireNativeComponent,
  Platform,
} from "react-native";
import type { LiveMetrics } from "@harsimranjit/edgeflow-sdk";
import { CAMERA_COMPONENT_NAME, edgeflow, FACEMESH_MODEL, readLiveMetrics } from "../edgeflow/sdk";
import { errorFor, type LiveErrorCode } from "../edgeflow/liveErrors";
import { colors, radius, spacing } from "../theme";

interface NativeCameraProps {
  style?: object;
  paused: boolean;
  meshVisible: boolean;
  overlayStyle: string;
  filterStyle: string;
}

const EdgeFlowCameraView = (Platform.OS === "ios"
  ? requireNativeComponent<NativeCameraProps>(CAMERA_COMPONENT_NAME)
  : () => (
      <View style={{ flex: 1, alignItems: "center", justifyContent: "center", backgroundColor: "#05070c", padding: 24 }}>
        <Text style={{ color: "#cbd5e1", fontSize: 14, textAlign: "center", lineHeight: 20 }}>
          Live AR camera preview is iOS-only in this build.{"\n"}Photo Coach, Face Effects Studio and Gallery work on Android.
        </Text>
      </View>
    )) as React.ComponentType<NativeCameraProps>;

type FilterStyle = "none" | "glasses" | "hat" | "paint" | "neon";

const EFFECTS: { id: FilterStyle; label: string; glyph: string }[] = [
  { id: "none", label: "None", glyph: "○" },
  { id: "glasses", label: "Glasses", glyph: "◉" },
  { id: "hat", label: "Hat", glyph: "▲" },
  { id: "paint", label: "Paint", glyph: "◐" },
  { id: "neon", label: "Neon", glyph: "◎" },
];

const STREAM_ERROR_MAP: Record<string, LiveErrorCode> = {
  permission_denied: "permission_denied",
  camera_unavailable: "camera_unavailable",
  model_unavailable: "model_unavailable",
};

export function CameraScreen() {
  const [started, setStarted] = useState(false);
  const [paused, setPaused] = useState(false);
  const [effect, setEffect] = useState<FilterStyle>("none");
  const [showLandmarks, setShowLandmarks] = useState(false);
  const [live, setLive] = useState<LiveMetrics | null>(null);
  const [errorCode, setErrorCode] = useState<LiveErrorCode | null>(null);

  useEffect(() => {
    if (!started) return undefined;
    let cancelled = false;
    const poll = async () => {
      const stats = await readLiveMetrics();
      if (cancelled) return;
      setLive(stats);
      if (stats) {
        const mapped = STREAM_ERROR_MAP[stats.streamState];
        if (mapped && mapped !== "model_unavailable") setErrorCode(mapped);
        if (stats.streamState === "camera_active" && errorCode === "permission_denied") setErrorCode(null);
      }
    };
    void poll();
    const timer = setInterval(() => void poll(), 500);
    return () => {
      cancelled = true;
      clearInterval(timer);
    };
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [started]);

  function startCamera() {
    if (!edgeflow.available) {
      setErrorCode("sdk_missing_live_api");
      return;
    }
    setErrorCode(null);
    setLive(null);
    setPaused(false);
    setStarted(true);
  }

  function stopCamera() {
    setStarted(false);
    setPaused(false);
    setLive(null);
    setErrorCode(null);
  }

  const streamState = live?.streamState ?? (started ? "starting" : "idle");
  const active = started && !paused && streamState === "camera_active";
  const noFace = started && live != null && live.processedFrames > 0 && (!live.faceDetected || live.presence < 0.5);
  const error = errorCode ? errorFor(errorCode) : null;

  if (!started) {
    return (
      <View style={styles.hero}>
        <View style={styles.heroRing}>
          <View style={styles.heroFace}>
            <View style={styles.heroEyeRow}>
              <View style={styles.heroEye} />
              <View style={styles.heroEye} />
            </View>
            <View style={styles.heroMouth} />
          </View>
        </View>
        <Text style={styles.heroTitle}>EdgeFlow Lens</Text>
        <Text style={styles.heroSubtitle}>
          Live AR filters that run entirely on this phone. Nothing leaves your device.
        </Text>
        {error ? (
          <View style={styles.errorBanner}>
            <Text style={styles.errorTitle}>{error.title}</Text>
            <Text style={styles.errorBody}>{error.message}</Text>
          </View>
        ) : null}
        <Pressable
          accessibilityRole="button"
          accessibilityLabel="Start camera"
          onPress={startCamera}
          style={({ pressed }) => [styles.startButton, pressed && { opacity: 0.85 }]}
        >
          <Text style={styles.startButtonText}>Start camera</Text>
        </Pressable>
        <Text style={styles.heroFootnote}>
          Front camera · {FACEMESH_MODEL.name} face tracking via EdgeFlow · on-device
        </Text>
      </View>
    );
  }

  return (
    <View style={styles.stage}>
      <EdgeFlowCameraView
        style={StyleSheet.absoluteFill}
        paused={paused}
        meshVisible={showLandmarks}
        overlayStyle="combined"
        filterStyle={effect}
      />

      <View style={styles.topBar} pointerEvents="box-none">
        <View style={[styles.livePill, active ? styles.livePillActive : styles.livePillIdle]}>
          <View style={[styles.liveDot, active ? styles.liveDotActive : styles.liveDotIdle]} />
          <Text style={styles.liveText}>{active ? "LIVE" : paused ? "PAUSED" : streamState === "starting" ? "STARTING" : "STANDBY"}</Text>
        </View>
        <View style={{ flex: 1 }} />
        <Pressable
          accessibilityRole="button"
          accessibilityLabel="Stop camera"
          onPress={stopCamera}
          style={({ pressed }) => [styles.stopPill, pressed && { opacity: 0.8 }]}
        >
          <Text style={styles.stopPillText}>Stop</Text>
        </Pressable>
      </View>

      {noFace && !paused ? (
        <View style={styles.noFaceHint} pointerEvents="none">
          <Text style={styles.noFaceText}>Show your face to try this effect</Text>
        </View>
      ) : null}

      {error ? (
        <View style={styles.errorOverlay}>
          <Text style={styles.errorTitle}>{error.title}</Text>
          <Text style={styles.errorBody}>{error.message}</Text>
          <Pressable
            accessibilityRole="button"
            accessibilityLabel="Try again"
            onPress={() => {
              setErrorCode(null);
              setStarted(false);
            }}
            style={({ pressed }) => [styles.retryButton, pressed && { opacity: 0.8 }]}
          >
            <Text style={styles.retryText}>Close</Text>
          </Pressable>
        </View>
      ) : null}

      <View style={styles.bottomPanel}>
        <ScrollView
          horizontal
          showsHorizontalScrollIndicator={false}
          contentContainerStyle={styles.carousel}
        >
          {EFFECTS.map((item) => {
            const selected = effect === item.id;
            return (
              <Pressable
                key={item.id}
                accessibilityRole="button"
                accessibilityLabel={`${item.label} effect`}
                accessibilityState={{ selected }}
                onPress={() => setEffect(item.id)}
                style={[styles.effectCard, selected && styles.effectCardSelected]}
              >
                <Text style={[styles.effectGlyph, selected && { color: colors.accent }]}>{item.glyph}</Text>
                <Text style={[styles.effectLabel, selected && { color: colors.text }]}>{item.label}</Text>
              </Pressable>
            );
          })}
        </ScrollView>

        <View style={styles.controlsRow}>
          <Pressable
            accessibilityRole="button"
            accessibilityLabel={paused ? "Resume" : "Pause"}
            onPress={() => setPaused((value) => !value)}
            style={({ pressed }) => [styles.controlButton, pressed && { opacity: 0.8 }]}
          >
            <Text style={styles.controlGlyph}>{paused ? "▶" : "❚❚"}</Text>
            <Text style={styles.controlLabel}>{paused ? "Resume" : "Pause"}</Text>
          </Pressable>

          <Pressable
            accessibilityRole="button"
            accessibilityLabel={showLandmarks ? "Hide landmarks" : "Show landmarks"}
            accessibilityState={{ selected: showLandmarks }}
            onPress={() => setShowLandmarks((value) => !value)}
            style={[styles.controlButton, showLandmarks && styles.controlButtonSelected]}
          >
            <Text style={styles.controlGlyph}>✳</Text>
            <Text style={styles.controlLabel}>Landmarks</Text>
          </Pressable>

          <Pressable
            accessibilityRole="button"
            accessibilityLabel="Stop camera"
            onPress={stopCamera}
            style={({ pressed }) => [styles.controlButton, pressed && { opacity: 0.8 }]}
          >
            <Text style={styles.controlGlyph}>■</Text>
            <Text style={styles.controlLabel}>Stop</Text>
          </Pressable>
        </View>
        {started && streamState === "starting" ? (
          <View style={styles.startingRow}>
            <ActivityIndicator color={colors.accent} size="small" />
            <Text style={styles.startingText}>Starting camera…</Text>
          </View>
        ) : null}
      </View>
    </View>
  );
}

const styles = StyleSheet.create({
  hero: {
    flex: 1,
    backgroundColor: colors.cameraOff,
    alignItems: "center",
    justifyContent: "center",
    paddingHorizontal: 30,
    gap: 12,
  },
  heroRing: {
    width: 132,
    height: 132,
    borderRadius: 66,
    borderWidth: 1,
    borderColor: "#1d3346",
    alignItems: "center",
    justifyContent: "center",
    marginBottom: 8,
  },
  heroFace: {
    width: 86,
    height: 108,
    borderRadius: 48,
    borderWidth: 2,
    borderColor: "#2c4a63",
    alignItems: "center",
    justifyContent: "center",
    gap: 12,
  },
  heroEyeRow: { flexDirection: "row", gap: 26 },
  heroEye: { width: 14, height: 7, borderRadius: 4, backgroundColor: "#2c4a63" },
  heroMouth: { width: 26, height: 8, borderBottomWidth: 2, borderBottomColor: "#2c4a63", borderRadius: 4 },
  heroTitle: { color: colors.text, fontSize: 32, fontWeight: "800", letterSpacing: -0.6 },
  heroSubtitle: { color: colors.muted, fontSize: 14, lineHeight: 21, textAlign: "center", maxWidth: 300 },
  startButton: {
    marginTop: 14,
    minHeight: 56,
    minWidth: 220,
    borderRadius: 28,
    backgroundColor: colors.accent,
    alignItems: "center",
    justifyContent: "center",
    paddingHorizontal: 28,
  },
  startButtonText: { color: "#06251d", fontSize: 17, fontWeight: "800" },
  heroFootnote: { color: colors.faint, fontSize: 11, textAlign: "center", marginTop: 6 },
  errorBanner: {
    marginTop: 8,
    backgroundColor: colors.warnDark,
    borderColor: "#7a5a25",
    borderWidth: 1,
    borderRadius: radius.md,
    padding: 12,
    gap: 4,
  },
  errorTitle: { color: colors.text, fontSize: 13, fontWeight: "800" },
  errorBody: { color: colors.muted, fontSize: 12, lineHeight: 17 },
  stage: { flex: 1, backgroundColor: "#000000" },
  topBar: {
    position: "absolute",
    top: 10,
    left: 14,
    right: 14,
    flexDirection: "row",
    alignItems: "center",
    gap: 8,
  },
  livePill: {
    flexDirection: "row",
    alignItems: "center",
    gap: 6,
    paddingHorizontal: 10,
    paddingVertical: 6,
    borderRadius: 999,
    backgroundColor: "rgba(8, 12, 18, 0.72)",
  },
  livePillActive: { borderWidth: 1, borderColor: "rgba(79, 209, 165, 0.55)" },
  livePillIdle: { borderWidth: 1, borderColor: "rgba(109, 127, 146, 0.4)" },
  liveDot: { width: 8, height: 8, borderRadius: 4 },
  liveDotActive: { backgroundColor: colors.accent },
  liveDotIdle: { backgroundColor: colors.faint },
  liveText: { color: colors.text, fontSize: 10, fontWeight: "800", letterSpacing: 0.9 },
  stopPill: {
    paddingHorizontal: 14,
    paddingVertical: 7,
    borderRadius: 999,
    backgroundColor: "rgba(8, 12, 18, 0.72)",
    borderWidth: 1,
    borderColor: "rgba(255, 122, 122, 0.5)",
  },
  stopPillText: { color: colors.danger, fontSize: 12, fontWeight: "700" },
  noFaceHint: {
    position: "absolute",
    left: 0,
    right: 0,
    bottom: 232,
    alignItems: "center",
  },
  noFaceText: {
    color: colors.text,
    fontSize: 13,
    fontWeight: "600",
    backgroundColor: "rgba(8, 12, 18, 0.72)",
    paddingHorizontal: 14,
    paddingVertical: 8,
    borderRadius: 999,
    overflow: "hidden",
  },
  errorOverlay: {
    position: "absolute",
    left: 18,
    right: 18,
    top: "30%",
    backgroundColor: "rgba(15, 20, 28, 0.94)",
    borderColor: "#7a5a25",
    borderWidth: 1,
    borderRadius: radius.lg,
    padding: 16,
    gap: 8,
  },
  retryButton: {
    marginTop: 4,
    alignSelf: "flex-start",
    paddingHorizontal: 14,
    paddingVertical: 8,
    borderRadius: 999,
    backgroundColor: colors.surfaceRaised,
    borderWidth: 1,
    borderColor: colors.border,
  },
  retryText: { color: colors.text, fontSize: 12, fontWeight: "700" },
  bottomPanel: {
    position: "absolute",
    left: 0,
    right: 0,
    bottom: 0,
    paddingTop: 12,
    // The tab bar overlays the bottom of the camera stage; keep the controls
    // above it and let the panel background cover the native view's HUD strip.
    paddingBottom: 96,
    backgroundColor: "rgba(6, 10, 15, 0.96)",
    gap: 10,
  },
  carousel: { paddingHorizontal: 14, gap: 8 },
  effectCard: {
    width: 74,
    alignItems: "center",
    justifyContent: "center",
    paddingVertical: 8,
    gap: 4,
    borderRadius: 16,
    backgroundColor: "rgba(24, 35, 49, 0.82)",
    borderWidth: 1,
    borderColor: "rgba(36, 50, 66, 0.9)",
  },
  effectCardSelected: { borderColor: colors.accent, backgroundColor: colors.accentDark },
  effectGlyph: { color: colors.muted, fontSize: 20, fontWeight: "700" },
  effectLabel: { color: colors.muted, fontSize: 11, fontWeight: "700" },
  controlsRow: {
    flexDirection: "row",
    justifyContent: "center",
    alignItems: "center",
    gap: 26,
  },
  controlButton: {
    alignItems: "center",
    justifyContent: "center",
    minWidth: 64,
    minHeight: 52,
    gap: 2,
    paddingHorizontal: 10,
    borderRadius: 14,
    borderWidth: 1,
    borderColor: "transparent",
  },
  controlButtonSelected: { borderColor: colors.accent, backgroundColor: colors.accentDark },
  controlGlyph: { color: colors.text, fontSize: 17, fontWeight: "700" },
  controlLabel: { color: colors.muted, fontSize: 10, fontWeight: "700" },
  startingRow: { flexDirection: "row", justifyContent: "center", alignItems: "center", gap: 8 },
  startingText: { color: colors.muted, fontSize: 12 },
});
