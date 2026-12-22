import React, { useEffect, useState } from "react";
import { Pressable, StyleSheet, Text, View } from "react-native";
import { Badge, Card, KeyValue, UnavailableMetric } from "../components/Ui";
import {
  capabilities,
  FACEMESH_MODEL,
  nativeIdentity,
  PACKAGE_INTEGRITY,
  PACKAGE_NAME,
  PACKAGE_VERSION,
  readLiveMetrics,
  REGISTRY_URL,
  sdkSnapshot,
} from "../edgeflow/sdk";
import { runSampleModel } from "../edgeflow/runPack";
import type { LiveMetrics } from "@harsimranjit/edgeflow-sdk";
import { colors, spacing } from "../theme";

export function DiagnosticsScreen() {
  const native = nativeIdentity();
  const [live, setLive] = useState<LiveMetrics | null>(null);
  const [smokeState, setSmokeState] = useState<string | null>(null);

  useEffect(() => {
    let cancelled = false;
    const load = async () => {
      const stats = await readLiveMetrics();
      if (!cancelled) setLive(stats);
    };
    void load();
    const timer = setInterval(() => {
      void load();
    }, 1000);
    return () => {
      cancelled = true;
      clearInterval(timer);
    };
  }, []);

  async function runSmokeTest() {
    setSmokeState("Running bundled Face Mesh through the EdgeFlow M0 facade…");
    try {
      const result = await runSampleModel("facemesh");
      setSmokeState(
        `OK · input [${result.inputShape.join(",")}] → output [${result.outputShape.join(",")}] · ${result.outputLength} floats · warm ${result.warmMs} ms · predict ${result.predictMs} ms`,
      );
    } catch (error) {
      setSmokeState(`Failed: ${error instanceof Error ? error.message : String(error)}`);
    }
  }

  const hasLiveSample = live != null && (live.cameraFrames > 0 || live.processedFrames > 0);
  const idleReason = "No live session active — open the Camera tab and tap Start camera";
  const f = (value: number, digits = 1) => value.toFixed(digits);

  return (
    <View style={styles.root}>
      <Card title="Privacy" subtitle="EdgeFlow Lens is offline-first.">
        <View style={styles.badgeRow}>
          <Badge label="no account" tone="ok" />
          <Badge label="no cloud inference" tone="ok" />
          <Badge label="no face identification" tone="ok" />
          <Badge label="no emotion labels" tone="ok" />
        </View>
        <Text style={styles.footnote}>
          Camera frames, photos, landmarks and creations stay on this phone. Diagnostics contain only counters and version strings —
          never image content. Photos are analysed only when you choose them; gallery items can be deleted at any time.
        </Text>
      </Card>

      <Card title="On-device inference check">
        <Text style={styles.footnote}>
          Runs the bundled Face Mesh model once through the public EdgeFlow facade (createEngine → createPredictor → warm → predict)
          with a synthetic input tensor. No camera or photo is used.
        </Text>
        <Pressable
          accessibilityRole="button"
          accessibilityLabel="Run on-device inference check"
          onPress={() => void runSmokeTest()}
          style={({ pressed }) => [styles.smokeButton, pressed && { opacity: 0.8 }]}
        >
          <Text style={styles.smokeButtonText}>Run inference check</Text>
        </Pressable>
        {smokeState ? <Text style={styles.smokeResult}>{smokeState}</Text> : null}
      </Card>

      <Card title="SDK & runtime identity">
        <KeyValue label="Package" value={`${PACKAGE_NAME}@${PACKAGE_VERSION}`} />
        <KeyValue label="Registry tarball" value={REGISTRY_URL} />
        <KeyValue label="Integrity" value={PACKAGE_INTEGRITY} />
        <KeyValue label="SDK version" value={sdkSnapshot.sdkVersion} />
        <KeyValue label="Surface" value={sdkSnapshot.surfaceVersion} />
        <KeyValue label="C ABI version" value={`v${sdkSnapshot.abiVersion} (frozen, additively extended)`} />
        <KeyValue
          label="JS facade available"
          value={sdkSnapshot.available ? "Yes" : "No — missing native EdgeFlow module"}
          tone={sdkSnapshot.available ? undefined : "warn"}
        />
        <KeyValue
          label="Native module"
          value={native.available ? "Available — iOS native module linked" : "Unavailable"}
          tone={native.available ? undefined : "warn"}
        />
        <KeyValue label="Native ABI / version" value={`${native.abiVersion} / ${native.runtimeVersion}`} tone={native.available ? undefined : "muted"} />
        <KeyValue
          label="Runtime identity"
          value={native.available ? "ExecuTorch 1.5.0 portable kernels via EdgeFlow C ABI v1" : "Unavailable"}
          tone={native.available ? undefined : "warn"}
        />
        <KeyValue label="Load detail" value={native.reason || sdkSnapshot.loadError || "None"} tone={native.available ? "muted" : "warn"} />
        <KeyValue label="Status names" value={`${sdkSnapshot.statusCount} (0–19); statusNameFor(19) = ${sdkSnapshot.statusName19}`} />
      </Card>

      <Card
        title="Model identity & contract"
        subtitle="Bundled Face Mesh model from the installed package; not M1/M2 registry-verified."
      >
        <KeyValue label="Model" value={`${FACEMESH_MODEL.name} ${FACEMESH_MODEL.version}`} />
        <KeyValue label="Source" value={FACEMESH_MODEL.source} />
        <KeyValue label="License" value={FACEMESH_MODEL.license} />
        <KeyValue label="Size" value={`${FACEMESH_MODEL.sizeBytes.toLocaleString()} bytes`} />
        <KeyValue label="Digest" value={`sha256 ${FACEMESH_MODEL.sha256}`} />
        <KeyValue label="Input contract" value={FACEMESH_MODEL.input} />
        <KeyValue label="Output contract" value={FACEMESH_MODEL.output} />
        <KeyValue label="Trust status" value={FACEMESH_MODEL.trustStatus} tone="warn" />
      </Card>

      <Card title="Capability report (public SDK)" subtitle="Read from CAPABILITY_REPORT / capabilityReport() at runtime; M1–M10 language bindings remain gated.">
        <View style={styles.tableHeader}>
          <Text style={[styles.th, { width: 42 }]}>M#</Text>
          <Text style={[styles.th, { flex: 1 }]}>Domain</Text>
          <Text style={[styles.th, { width: 72 }]}>Binding</Text>
        </View>
        {capabilities.map((row) => (
          <View key={row.milestone} style={styles.tableRow}>
            <Text style={[styles.td, { width: 42, color: colors.text, fontWeight: "700" }]}>{row.milestone}</Text>
            <View style={{ flex: 1 }}>
              <Text style={styles.td}>{row.domain}</Text>
              <Text style={styles.rowNote}>{row.note}</Text>
            </View>
            <View style={{ width: 72, alignItems: "flex-start" }}>
              <Badge label={row.binding} tone={row.binding === "verified" ? "ok" : "warn"} />
            </View>
          </View>
        ))}
      </Card>

      <Card
        title="Live performance metrics"
        subtitle="Measured by the packaged native camera view and read through edgeflow.liveMetrics(). Values are shown only when a live session has produced samples."
      >
        {hasLiveSample && live ? (
          <>
            <KeyValue label="Stream state" value={live.streamState} />
            <KeyValue label="Camera FPS" value={f(live.cameraFps)} />
            <KeyValue label="Inference FPS" value={f(live.inferFps)} />
            <KeyValue label="Render FPS" value={f(live.renderFps)} />
            <KeyValue label="Inference latency p50 / p95 / p99" value={`${f(live.inferP50Ms)} / ${f(live.inferP95Ms)} / ${f(live.inferP99Ms)} ms (n=${live.samples})`} />
            <KeyValue label="End-to-end latency p50 / p95 / p99" value={`${f(live.e2eP50Ms)} / ${f(live.e2eP95Ms)} / ${f(live.e2eP99Ms)} ms (n=${live.samples})`} />
            <KeyValue label="Processed / captured frames" value={`${live.processedFrames} / ${live.cameraFrames}`} />
            <KeyValue label="Frame drops" value={`queue overwrite ${live.queueDrops} (capacity ${live.queueCapacity}, high-water ${live.queueHighWater})`} />
            <KeyValue label="Stale results" value={`${live.staleResults} (threshold ${live.staleThresholdMs} ms)`} />
            <KeyValue label="Queue depth / high-water" value={`${live.queueDepth} / ${live.queueHighWater}`} />
            <KeyValue label="Predictor errors" value={`${live.predictErrors}`} />
            <KeyValue label="Memory footprint" value={`${f(live.footprintMB)} MB`} />
            <KeyValue label="Last result binding" value={`seq ${live.lastResultSeq} · capture ts ${f(live.lastCaptureTimestampMs, 0)} ms · age ${f(live.lastAgeMs, 0)} ms`} />
            <KeyValue
              label="Face status"
              value={live.faceDetected && live.presence >= 0.5 ? `tracked (presence ${f(live.presence, 3)})` : `no face — overlay cleared (presence ${f(live.presence, 3)})`}
            />
            <KeyValue label="Last error" value={live.lastError || "none"} tone={live.lastError ? "warn" : "muted"} />
          </>
        ) : (
          <>
            {[
              "Camera FPS",
              "Inference FPS",
              "Render FPS",
              "Inference latency p50 / p95 / p99",
              "End-to-end latency p50 / p95 / p99",
              "Processed / captured frames",
              "Frame drops by reason",
              "Stale results",
              "Queue depth / high-water",
              "Predictor errors",
              "Memory footprint",
              "Session / stream state",
            ].map((label) => (
              <UnavailableMetric key={label} label={label} reason={idleReason} />
            ))}
          </>
        )}
      </Card>

      <Card title="Licenses & attribution">
        <KeyValue label="Face Mesh architecture / weights" value="Apache-2.0 (Google MediaPipe; PyTorch port Apache-2.0)" />
        <KeyValue label="Bundled model digest" value={`sha256 ${FACEMESH_MODEL.sha256}`} />
        <KeyValue label="App" value="MIT" />
        <KeyValue label="EdgeFlow SDK package" value="MIT" tone="muted" />
      </Card>

      <Card title="Evidence discipline">
        <Text style={styles.footnote}>
          Only public package APIs are used: the createEdgeFlow facade (createEngine / createPredictor / warm / predict) plus the
          package's exported native reference camera view and liveMetrics snapshots. Raw camera frames and landmark arrays are
          rendered natively and are never logged, printed, stored or uploaded. Latency percentiles are derived from the native
          128-sample ring buffer; treat small sample counts as indicative.
        </Text>
      </Card>
    </View>
  );
}

const styles = StyleSheet.create({
  root: { gap: spacing.md },
  badgeRow: { flexDirection: "row", gap: 8, flexWrap: "wrap", marginTop: 4 },
  smokeButton: {
    minHeight: 44,
    borderRadius: 8,
    backgroundColor: colors.accentDark,
    borderWidth: 1,
    borderColor: colors.accent,
    alignItems: "center",
    justifyContent: "center",
    paddingHorizontal: 12,
  },
  smokeButtonText: { color: colors.accent, fontSize: 13, fontWeight: "700" },
  smokeResult: { color: colors.info, fontSize: 11, lineHeight: 16, fontWeight: "600" },
  tableHeader: { flexDirection: "row", paddingBottom: 6, borderBottomWidth: 1, borderBottomColor: colors.border },
  tableRow: { flexDirection: "row", alignItems: "flex-start", paddingVertical: 8, borderBottomWidth: StyleSheet.hairlineWidth, borderBottomColor: colors.border, gap: 6 },
  th: { color: colors.muted, fontSize: 10, fontWeight: "800", textTransform: "uppercase", letterSpacing: 0.4 },
  td: { color: colors.muted, fontSize: 11, lineHeight: 16 },
  rowNote: { color: colors.faint, fontSize: 10, lineHeight: 14, marginTop: 2 },
  footnote: { color: colors.faint, fontSize: 11, lineHeight: 16 },
});
