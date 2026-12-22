import React, { useEffect, useState } from "react";
import { ActivityIndicator, Image, StyleSheet, Text, View } from "react-native";
import { Badge, Button, Card, KeyValue } from "../components/Ui";
import { PhotoStage } from "../components/PhotoStage";
import { analyzePhoto, describeAnalysisError, type PhotoAnalysis } from "../edgeflow/photoAnalyze";
import { pickFromLibrary, takePhoto, type PickedPhoto } from "../edgeflow/pickPhoto";
import { colors, radius, spacing } from "../theme";

export function DiscoverScreen() {
  const [photo, setPhoto] = useState<PickedPhoto | null>(null);
  const [analysis, setAnalysis] = useState<PhotoAnalysis | null>(null);
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [showMesh, setShowMesh] = useState(true);
  const [showDetails, setShowDetails] = useState(false);

  async function run(picked: PickedPhoto) {
    setPhoto(picked);
    setAnalysis(null);
    setError(null);
    setBusy(true);
    try {
      const result = await analyzePhoto(picked.uri, picked.width, picked.height);
      setAnalysis(result);
    } catch (caught) {
      setError(describeAnalysisError(caught));
    } finally {
      setBusy(false);
    }
  }

  async function choose(source: "library" | "camera") {
    setError(null);
    const outcome = source === "library" ? await pickFromLibrary() : await takePhoto();
    if (outcome.status === "denied") {
      setError(outcome.message);
      return;
    }
    if (outcome.status === "cancelled") return;
    await run(outcome.photo);
  }

  // Dev/evidence aid: analyse the bundled synthetic sample photo on launch when the exact
  // build sets EXPO_PUBLIC_LENS_EVIDENCE_PHOTO=1 (lets device screenshots cover the real
  // EdgeFlow still-photo pipeline without a picker tap). Default is off.
  useEffect(() => {
    if (process.env.EXPO_PUBLIC_LENS_EVIDENCE_PHOTO !== "1") return;
    const source = Image.resolveAssetSource(require("../../assets/sample-face.png"));
    if (!source || !source.uri || !source.width || !source.height) return;
    void run({ uri: source.uri, width: source.width, height: source.height });
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, []);

  const face = analysis?.face ?? null;
  const image = analysis?.image ?? null;

  return (
    <View style={styles.root}>
      <Card
        title="Photo Coach"
        subtitle="Choose a photo and get measured, actionable tips. Analysis runs on-device with the EdgeFlow Face Mesh model — photos are never uploaded."
      >
        <View style={styles.row}>
          <View style={{ flex: 1 }}>
            <Button
              title="Choose photo"
              onPress={() => void choose("library")}
              accessibilityLabel="Choose a photo from the library"
            />
          </View>
          <View style={{ flex: 1 }}>
            <Button
              title="Take photo"
              variant="secondary"
              onPress={() => void choose("camera")}
              accessibilityLabel="Take a photo with the system camera"
            />
          </View>
        </View>
        <Text style={styles.footnote}>
          The full-screen camera tab is the live AR experience. This tool analyses a single still photo after it is taken.
        </Text>
      </Card>

      {photo ? (
        <PhotoStage
          uri={photo.uri}
          width={photo.width}
          height={photo.height}
          landmarks={analysis?.facePresent ? analysis.landmarks : null}
          effect="none"
          showMesh={showMesh && !!analysis?.facePresent}
        />
      ) : null}

      {busy ? (
        <Card>
          <View style={styles.busyRow}>
            <ActivityIndicator color={colors.accent} />
            <View style={{ flex: 1 }}>
              <Text style={styles.busyTitle}>Analysing on-device…</Text>
              <Text style={styles.footnote}>Cropping to 192×192 and running Face Mesh through EdgeFlow.</Text>
            </View>
          </View>
        </Card>
      ) : null}

      {error ? (
        <Card tone="warn" title="Could not analyse this photo">
          <Text style={styles.errorText}>{error}</Text>
        </Card>
      ) : null}

      {analysis && !busy ? (
        <>
          <Card title="Suggestions">
            {analysis.tips.map((tip) => (
              <View key={tip.id} style={styles.tipRow}>
                <View
                  style={[
                    styles.tipDot,
                    tip.tone === "ok"
                      ? { backgroundColor: colors.accent }
                      : tip.tone === "warn"
                        ? { backgroundColor: colors.warn }
                        : { backgroundColor: colors.info },
                  ]}
                />
                <Text style={styles.tipText}>{tip.text}</Text>
              </View>
            ))}
          </Card>

          <Card title="Measured">
            <View style={styles.row}>
              <Badge
                label={analysis.facePresent ? `face tracked · presence ${analysis.presence.toFixed(2)}` : "no face found"}
                tone={analysis.facePresent ? "ok" : "warn"}
              />
              <Badge label={`inference ${analysis.timings.predictMs} ms`} tone="info" />
            </View>
            <Button
              title={showMesh ? "Hide landmark points" : "Show landmark points"}
              variant="ghost"
              onPress={() => setShowMesh((value) => !value)}
              accessibilityLabel={showMesh ? "Hide landmark points" : "Show landmark points"}
            />
            <Button
              title={showDetails ? "Hide measurements" : "Show measurements"}
              variant="ghost"
              onPress={() => setShowDetails((value) => !value)}
              accessibilityLabel={showDetails ? "Hide measurements" : "Show measurements"}
            />
            {showDetails ? (
              <View style={styles.details}>
                <KeyValue
                  label="Face width in frame"
                  value={face ? `${(face.widthFraction * 100).toFixed(1)}%` : "—"}
                />
                <KeyValue
                  label="Face centre offset (x, y)"
                  value={face ? `${(face.dx * 100).toFixed(1)}%, ${(face.dy * 100).toFixed(1)}%` : "—"}
                />
                <KeyValue label="Head tilt" value={face ? `${face.rollDeg.toFixed(1)}°` : "—"} />
                <KeyValue label="Face touches frame edge" value={face ? (face.clipped ? "yes" : "no") : "—"} />
                <KeyValue label="Mean brightness" value={image ? `${image.meanLuma.toFixed(0)} / 255` : "—"} />
                <KeyValue
                  label="Dark / blown-out pixels"
                  value={
                    image
                      ? `${(image.clippedDarkFraction * 100).toFixed(1)}% / ${(image.clippedBrightFraction * 100).toFixed(1)}%`
                      : "—"
                  }
                />
                <KeyValue
                  label="Sharpness (Laplacian variance)"
                  value={image ? image.laplacianVariance.toFixed(1) : "—"}
                />
                <KeyValue label="Analysis time" value={`${analysis.timings.analyzeMs} ms total`} />
                <KeyValue label="Model" value={`${analysis.model.name} ${analysis.model.version}`} />
                <KeyValue label="Model trust" value={analysis.model.trustStatus} tone="warn" />
              </View>
            ) : null}
            <Text style={styles.footnote}>
              Measurements come from the 468 EdgeFlow landmarks and the 192×192 analysis crop. Tips use fixed thresholds (see
              docs/photo-coach.md); there is no invented quality score.
            </Text>
          </Card>
        </>
      ) : null}

      {!photo && !busy ? (
        <Card title="What the coach looks at">
          <Text style={styles.body}>
            Framing (face size, centring, tilt, cut-off edges), lighting (mean brightness and clipped pixels) and sharpness
            (Laplacian variance). Each suggestion appears only when its measurement crosses a documented threshold.
          </Text>
        </Card>
      ) : null}
    </View>
  );
}

const styles = StyleSheet.create({
  root: { gap: spacing.md },
  row: { flexDirection: "row", gap: spacing.sm, flexWrap: "wrap" },
  busyRow: { flexDirection: "row", alignItems: "center", gap: 12 },
  busyTitle: { color: colors.text, fontSize: 13, fontWeight: "700" },
  footnote: { color: colors.faint, fontSize: 11, lineHeight: 16 },
  body: { color: colors.muted, fontSize: 12, lineHeight: 18 },
  errorText: { color: colors.text, fontSize: 12, lineHeight: 18 },
  tipRow: { flexDirection: "row", alignItems: "flex-start", gap: 10, paddingVertical: 4 },
  tipDot: { width: 8, height: 8, borderRadius: 4, marginTop: 6 },
  tipText: { color: colors.text, fontSize: 13, lineHeight: 19, flex: 1 },
  details: {
    backgroundColor: colors.surfaceRaised,
    borderRadius: radius.sm,
    paddingHorizontal: 10,
    paddingVertical: 6,
  },
});
