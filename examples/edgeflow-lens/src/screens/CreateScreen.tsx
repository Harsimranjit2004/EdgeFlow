import React, { useEffect, useRef, useState } from "react";
import { ActivityIndicator, Image, StyleSheet, Text, View } from "react-native";
import * as Sharing from "expo-sharing";
import { captureRef } from "react-native-view-shot";
import { Badge, Button, Card, Pill } from "../components/Ui";
import { PhotoStage } from "../components/PhotoStage";
import { FACE_EFFECTS, type FaceEffectId } from "../components/FaceEffectOverlay";
import { analyzePhoto, describeAnalysisError, type PhotoAnalysis } from "../edgeflow/photoAnalyze";
import { saveToGallery } from "../edgeflow/galleryStore";
import { pickFromLibrary, takePhoto, type PickedPhoto } from "../edgeflow/pickPhoto";
import { colors, spacing } from "../theme";

const STRENGTHS = [
  { label: "Soft", value: 0.5 },
  { label: "Medium", value: 0.78 },
  { label: "Full", value: 1 },
];

export function CreateScreen() {
  const [photo, setPhoto] = useState<PickedPhoto | null>(null);
  const [analysis, setAnalysis] = useState<PhotoAnalysis | null>(null);
  const [effect, setEffect] = useState<FaceEffectId>("glasses");
  const [strength, setStrength] = useState(0.78);
  const [showOriginal, setShowOriginal] = useState(false);
  const [busy, setBusy] = useState(false);
  const [saving, setSaving] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [savedMessage, setSavedMessage] = useState<string | null>(null);
  const stageRef = useRef<React.ComponentRef<typeof View>>(null);

  async function run(picked: PickedPhoto) {
    setPhoto(picked);
    setAnalysis(null);
    setError(null);
    setSavedMessage(null);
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

  async function capture(): Promise<string> {
    if (!stageRef.current) throw new Error("preview is not ready yet");
    return captureRef(stageRef, { format: "png", quality: 1, result: "tmpfile" });
  }

  async function save() {
    setSaving(true);
    setError(null);
    setSavedMessage(null);
    try {
      const tmp = await capture();
      const item = await saveToGallery(tmp, "creation");
      setSavedMessage(`Saved to Gallery · ${item.name}`);
    } catch (caught) {
      setError(caught instanceof Error ? caught.message : String(caught));
    } finally {
      setSaving(false);
    }
  }

  async function share() {
    setError(null);
    try {
      const tmp = await capture();
      if (!(await Sharing.isAvailableAsync())) {
        setError("Sharing is not available on this device.");
        return;
      }
      await Sharing.shareAsync(tmp, { mimeType: "image/png", UTI: "public.png", dialogTitle: "Share your EdgeFlow Lens creation" });
    } catch (caught) {
      setError(caught instanceof Error ? caught.message : String(caught));
    }
  }

  // Dev/evidence aid: load the bundled synthetic sample photo on launch when the exact
  // build sets EXPO_PUBLIC_LENS_EVIDENCE_CREATE=1. Default is off.
  useEffect(() => {
    if (process.env.EXPO_PUBLIC_LENS_EVIDENCE_CREATE !== "1") return;
    const source = Image.resolveAssetSource(require("../../assets/sample-face.png"));
    if (!source || !source.uri || !source.width || !source.height) return;
    void run({ uri: source.uri, width: source.width, height: source.height });
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, []);

  // Dev/evidence aid: with EXPO_PUBLIC_LENS_EVIDENCE_SAVE=1 the exact build saves the composed
  // PNG once after analysis, exercising captureRef + gallery storage on device without a tap.
  const autoSaved = useRef(false);
  useEffect(() => {
    if (process.env.EXPO_PUBLIC_LENS_EVIDENCE_SAVE !== "1") return;
    if (!analysis || autoSaved.current) return;
    autoSaved.current = true;
    void save();
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [analysis]);

  const faceFound = analysis?.facePresent ?? false;
  const activeEffect: FaceEffectId = showOriginal || !faceFound ? "none" : effect;

  return (
    <View style={styles.root}>
      <Card
        title="Face Effects Studio"
        subtitle="Pick a photo, place an effect with EdgeFlow Face Mesh landmarks, then save or share a PNG. Everything runs on-device."
      >
        <View style={styles.row}>
          <View style={{ flex: 1 }}>
            <Button title="Choose photo" onPress={() => void choose("library")} accessibilityLabel="Choose a photo for the studio" />
          </View>
          <View style={{ flex: 1 }}>
            <Button
              title="Take photo"
              variant="secondary"
              onPress={() => void choose("camera")}
              accessibilityLabel="Take a photo for the studio"
            />
          </View>
        </View>
      </Card>

      {photo ? (
        <View style={styles.stageWrap}>
          <PhotoStage
            uri={photo.uri}
            width={photo.width}
            height={photo.height}
            landmarks={analysis?.facePresent ? analysis.landmarks : null}
            effect={activeEffect}
            showMesh={false}
            opacity={strength}
            innerRef={stageRef}
            rounded={false}
          />
        </View>
      ) : null}

      {busy ? (
        <Card>
          <View style={styles.busyRow}>
            <ActivityIndicator color={colors.accent} />
            <Text style={styles.busyText}>Finding your face with EdgeFlow on-device…</Text>
          </View>
        </Card>
      ) : null}

      {error ? (
        <Card tone="warn" title="Something went wrong">
          <Text style={styles.errorText}>{error}</Text>
        </Card>
      ) : null}

      {analysis && !busy ? (
        <>
          {!faceFound ? (
            <Card tone="warn" title="No face found">
              <Text style={styles.body}>
                Face effects need a visible, front-facing face. Try a closer photo or one with even lighting — the Photo Coach in
                Discover can tell you what to adjust.
              </Text>
            </Card>
          ) : null}
          <Card title="Effect">
            <View style={styles.pillRow}>
              {FACE_EFFECTS.map((item) => (
                <Pill
                  key={item.id}
                  label={item.label}
                  selected={effect === item.id}
                  onPress={() => {
                    setEffect(item.id);
                    setShowOriginal(false);
                  }}
                  accessibilityLabel={`${item.label} effect`}
                />
              ))}
            </View>
            <Text style={styles.label}>Strength</Text>
            <View style={styles.pillRow}>
              {STRENGTHS.map((item) => (
                <Pill
                  key={item.label}
                  label={item.label}
                  selected={Math.abs(strength - item.value) < 0.01}
                  onPress={() => setStrength(item.value)}
                  accessibilityLabel={`Effect strength ${item.label}`}
                />
              ))}
            </View>
            <View style={styles.row}>
              <View style={{ flex: 1 }}>
                <Button
                  title={showOriginal ? "Show effect" : "Hold to compare"}
                  variant="ghost"
                  onPress={() => setShowOriginal((value) => !value)}
                  accessibilityLabel={showOriginal ? "Show effect" : "Show original photo"}
                />
              </View>
              <View style={{ flex: 1 }}>
                <Button
                  title={saving ? "Saving…" : "Save to Gallery"}
                  onPress={() => void save()}
                  disabled={saving}
                  accessibilityLabel="Save creation to local gallery"
                />
              </View>
            </View>
            <Button title="Share PNG" variant="secondary" onPress={() => void share()} accessibilityLabel="Share creation as PNG" />
            <View style={styles.row}>
              <Badge label="EdgeFlow Face Mesh · on-device" tone="ok" />
              <Badge label={`inference ${analysis.timings.predictMs} ms`} tone="info" />
            </View>
            {savedMessage ? <Text style={styles.savedText}>{savedMessage}</Text> : null}
          </Card>
        </>
      ) : null}

      {!photo && !busy ? (
        <Card title="How it works">
          <Text style={styles.body}>
            Your photo is cropped to 192×192 and analysed by the bundled Face Mesh model through the EdgeFlow SDK on this device.
            The 468 landmarks place the effect; the preview is rendered locally and saved only when you tap Save.
          </Text>
        </Card>
      ) : null}
    </View>
  );
}

const styles = StyleSheet.create({
  root: { gap: spacing.md },
  row: { flexDirection: "row", gap: spacing.sm, flexWrap: "wrap" },
  pillRow: { flexDirection: "row", gap: 8, flexWrap: "wrap" },
  label: { color: colors.text, fontSize: 13, fontWeight: "700", marginTop: 4 },
  stageWrap: { borderRadius: 0, overflow: "hidden" },
  busyRow: { flexDirection: "row", alignItems: "center", gap: 12 },
  busyText: { color: colors.text, fontSize: 13, fontWeight: "600" },
  errorText: { color: colors.text, fontSize: 12, lineHeight: 18 },
  body: { color: colors.muted, fontSize: 12, lineHeight: 18 },
  savedText: { color: colors.accent, fontSize: 12, fontWeight: "700" },
});
