import React, { useEffect, useState } from "react";
import { ActivityIndicator, Pressable, StyleSheet, Text, View } from "react-native";
import * as FileSystem from "expo-file-system/legacy";
import { Badge, Card, KeyValue } from "../components/Ui";
import { FACEMESH_MODEL } from "../edgeflow/sdk";
import { verifyBundledFaceMesh, type ModelVerification } from "../edgeflow/modelCheck";
import { colors, radius, spacing } from "../theme";
import {
  installPack,
  installedStorageBytes,
  isInstalled,
  modelFileName,
  uninstallPack,
  type CatalogModel,
} from "../edgeflow/packStore";

const CATALOG_URL = (process.env.EXPO_PUBLIC_CATALOG_URL ?? "http://127.0.0.1:8787").replace(/\/$/, "");

const TASK_LABELS: Record<string, string> = {
  face_landmarks: "Face effects",
  person_segmentation: "Background tools",
  object_detection: "Object search",
  scene_classification: "Scene labels",
};

const BUILT_IN_EFFECTS = ["Glasses", "Hat", "Face Paint", "Neon"];

export function ModelScreen() {
  const [catalog, setCatalog] = useState<CatalogModel[] | null>(null);
  const [catalogError, setCatalogError] = useState<string | null>(null);
  const [installState, setInstallState] = useState<Record<string, string>>({});
  const [storageMB, setStorageMB] = useState<number | null>(null);
  const [showTechnical, setShowTechnical] = useState(false);
  const [verification, setVerification] = useState<ModelVerification | null>(null);
  const [verifying, setVerifying] = useState(false);
  const [verifyError, setVerifyError] = useState<string | null>(null);

  async function runVerification() {
    setVerifying(true);
    setVerifyError(null);
    const evidence = process.env.EXPO_PUBLIC_LENS_EVIDENCE_VERIFY === "1";
    let documentDir: string | null = null;
    try {
      documentDir = FileSystem.documentDirectory;
      if (!documentDir) throw new Error("app document directory unavailable");
      // EdgeFlow's C ABI takes filesystem paths, while Expo exposes file:// URIs.
      const modelsPath = `${decodeURIComponent(documentDir.replace(/^file:\/\//, ""))}models/`;
      const result = await verifyBundledFaceMesh(modelsPath, Math.floor(Date.now() / 1000));
      setVerification(result);
      if (evidence) {
        await FileSystem.writeAsStringAsync(`${documentDir}models/verification-result.json`, JSON.stringify(result, null, 2)).catch(
          () => undefined,
        );
      }
    } catch (error) {
      const message = error instanceof Error ? error.message : String(error);
      setVerifyError(message);
      if (evidence && documentDir) {
        await FileSystem.writeAsStringAsync(`${documentDir}models/verification-result.json`, JSON.stringify({ error: message })).catch(
          () => undefined,
        );
      }
    } finally {
      setVerifying(false);
    }
  }

  useEffect(() => {
    if (process.env.EXPO_PUBLIC_LENS_EVIDENCE_VERIFY === "1") void runVerification();
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, []);

  useEffect(() => {
    let cancelled = false;
    (async () => {
      const localBytes = await installedStorageBytes();
      if (!cancelled) setStorageMB(localBytes / 1024 / 1024);
      try {
        const response = await fetch(`${CATALOG_URL}/v1/models`);
        if (!response.ok) throw new Error(`HTTP ${response.status}`);
        const payload = (await response.json()) as { models?: CatalogModel[] };
        if (!cancelled) {
          const models = payload.models ?? [];
          setCatalog(models);
          setCatalogError(null);
          const installed: Record<string, string> = {};
          for (const model of models) {
            if (await isInstalled(model.modelId.split(".").pop() ?? model.modelId)) installed[model.modelId] = "installed";
          }
          if (!cancelled && Object.keys(installed).length > 0) setInstallState((prev) => ({ ...prev, ...installed }));
        }
      } catch (error) {
        if (!cancelled) setCatalogError(error instanceof Error ? error.message : String(error));
      }
    })();
    return () => {
      cancelled = true;
    };
  }, []);

  async function handleUninstall(model: CatalogModel) {
    try {
      await uninstallPack(model.modelId);
      setInstallState((prev) => ({ ...prev, [model.modelId]: "not installed" }));
      setStorageMB((await installedStorageBytes()) / 1024 / 1024);
    } catch (error) {
      setInstallState((prev) => ({
        ...prev,
        [model.modelId]: `Uninstall failed: ${error instanceof Error ? error.message : String(error)}`,
      }));
    }
  }

  async function handleInstall(model: CatalogModel) {
    setInstallState((prev) => ({ ...prev, [model.modelId]: "Downloading…" }));
    try {
      await installPack(model, CATALOG_URL, (status) =>
        setInstallState((prev) => ({ ...prev, [model.modelId]: status[0].toUpperCase() + status.slice(1) + "…" })),
      );
      setInstallState((prev) => ({ ...prev, [model.modelId]: "installed" }));
      setStorageMB((await installedStorageBytes()) / 1024 / 1024);
    } catch (error) {
      setInstallState((prev) => ({
        ...prev,
        [model.modelId]: `Failed: ${error instanceof Error ? error.message : String(error)}`,
      }));
    }
  }

  return (
    <View style={styles.root}>
      <Card
        title="Effects & Models"
        subtitle="Add on-device experiences to EdgeFlow Lens. Downloads are checked by size and SHA-256 on this phone before anything is used."
      >
        <View style={styles.badgeRow}>
          <Badge label="verified downloads" tone="ok" />
          <Badge label="works offline after install" tone="ok" />
          <Badge label="no account" tone="info" />
        </View>
      </Card>

      <Card title="Included with Lens" subtitle="Face Mesh ships with the app and powers every live AR filter, the Photo Coach and the Face Effects Studio.">
        <View style={styles.includedHeader}>
          <Text style={styles.modelName}>Face Mesh</Text>
          <Badge label="included" tone="ok" />
        </View>
        <Text style={styles.modelDesc}>468-point face tracking for AR filters and photo analysis, running through EdgeFlow on this device.</Text>
        <View style={styles.effectRow}>
          {BUILT_IN_EFFECTS.map((name) => (
            <View key={name} style={styles.effectChip}>
              <Text style={styles.effectChipText}>{name}</Text>
            </View>
          ))}
        </View>
        <Text style={styles.footnote}>
          {FACEMESH_MODEL.name} {FACEMESH_MODEL.version} · {FACEMESH_MODEL.license} · {(FACEMESH_MODEL.sizeBytes / 1024 / 1024).toFixed(2)} MB ·
          bundled reference model (not signed by an EdgeFlow registry in SDK 2.2.0)
        </Text>
      </Card>

      <Card
        title="EdgeFlow model verification"
        subtitle="Registers the bundled Face Mesh with the on-device EdgeFlow model registry (M1), verifies its signed manifest and artifact digest (M2), and resolves it against the probed runtime snapshot (M3)."
      >
        <Pressable
          accessibilityRole="button"
          accessibilityLabel="Run on-device EdgeFlow model verification"
          onPress={() => void runVerification()}
          disabled={verifying}
          style={({ pressed }) => [styles.verifyButton, pressed && { opacity: 0.8 }, verifying && { opacity: 0.6 }]}
        >
          <Text style={styles.verifyButtonText}>{verifying ? "Verifying on-device…" : "Run on-device verification"}</Text>
        </Pressable>
        {verifying ? (
          <View style={styles.verifyRow}>
            <ActivityIndicator color={colors.accent} />
            <Text style={styles.footnote}>EdgeFlow registry, trust store and runtime probe running…</Text>
          </View>
        ) : null}
        {verifyError ? <Text style={styles.warnText}>Verification failed: {verifyError}</Text> : null}
        {verification ? (
          <View style={styles.steps}>
            <View style={styles.badgeRow}>
              <Badge label={verification.ok ? "all checks passed" : "see details"} tone={verification.ok ? "ok" : "warn"} />
              <Badge label={`digest ${verification.manifestDigest ? `${verification.manifestDigest.slice(0, 12)}…` : "—"}`} tone="info" />
              {verification.generation != null ? <Badge label={`generation ${verification.generation}`} tone="neutral" /> : null}
            </View>
            {verification.steps.map((step) => (
              <View key={step.id} style={styles.stepRow}>
                <Text style={[styles.stepMark, step.ok ? { color: colors.accent } : { color: colors.warn }]}>{step.ok ? "✓" : "!"}</Text>
                <View style={{ flex: 1 }}>
                  <Text style={styles.stepLabel}>{step.label}</Text>
                  <Text style={styles.stepDetail}>{step.detail}</Text>
                </View>
              </View>
            ))}
            {verification.trustReusedFromM1Fallback ? (
              <Text style={styles.footnote}>
                EdgeFlow trust verification is fail-closed: a repeated verification of the same signed metadata is rejected by the durable
                freshness policy, so this run continued with the M1 registry path.
              </Text>
            ) : null}
          </View>
        ) : (
          <Text style={styles.footnote}>
            Signs are checked against the development trust root bundled in this app (assets/trust) with Ed25519. Nothing is uploaded.
          </Text>
        )}
      </Card>

      <Card title="Storage">
        <KeyValue label="Model storage used" value={storageMB == null ? "…" : `${storageMB.toFixed(1)} MB`} />
        <KeyValue label="Installed packs" value={`${Object.values(installState).filter((s) => s === "installed").length}`} />
        <KeyValue label="Storage location" value="App-private Documents/models" tone="muted" />
      </Card>

      <Card
        title="Discover more"
        subtitle={`Catalog: ${CATALOG_URL} (local catalog service used for development).`}
      >
        {catalogError ? (
          <Text style={styles.warnText}>
            The catalog isn't reachable right now, so extra packs can't be listed. Built-in effects keep working offline. ({catalogError})
          </Text>
        ) : catalog == null ? (
          <Text style={styles.body}>Looking for packs…</Text>
        ) : (
          catalog
            .filter((model) => model.modelId !== "org.edgeflow.facemesh")
            .map((model) => {
              const state = installState[model.modelId] ?? "";
              const installed = state === "installed";
              const available = model.status === "available";
              return (
                <View key={model.modelId} style={styles.catalogRow}>
                  <View style={styles.includedHeader}>
                    <Text style={styles.modelName}>{model.displayName}</Text>
                    <Badge
                      label={installed ? "installed" : available ? "download" : "coming soon"}
                      tone={installed ? "ok" : available ? "info" : "neutral"}
                    />
                  </View>
                  <Text style={styles.catalogMeta}>
                    {TASK_LABELS[model.task] ?? model.task}
                    {model.artifactSize ? ` · ${(model.artifactSize / 1024 / 1024).toFixed(2)} MB` : ""} · {model.license.spdx}
                  </Text>
                  <Text style={styles.catalogDesc}>{model.description}</Text>
                  {available && !installed ? (
                    <Pressable
                      accessibilityRole="button"
                      accessibilityLabel={`Download and verify ${model.displayName}`}
                      onPress={() => void handleInstall(model)}
                      style={({ pressed }) => [styles.installButton, pressed && { opacity: 0.75 }]}
                    >
                      <Text style={styles.installButtonText}>{state || "Download & verify"}</Text>
                    </Pressable>
                  ) : null}
                  {available && state && !installed ? <Text style={styles.statusLine}>{state}</Text> : null}
                  {installed ? (
                    <Pressable
                      accessibilityRole="button"
                      accessibilityLabel={`Remove ${model.displayName}`}
                      onPress={() => void handleUninstall(model)}
                      style={({ pressed }) => [styles.deleteButton, pressed && { opacity: 0.75 }]}
                    >
                      <Text style={styles.deleteButtonText}>Remove {modelFileName(model.modelId)}</Text>
                    </Pressable>
                  ) : null}
                  {!available ? (
                    <Text style={styles.footnote}>Not converted for on-device use yet. It will appear here once a verified build is available.</Text>
                  ) : null}
                  {!available && state && state !== "installed" && state !== "not installed" ? (
                    <Text style={styles.statusLine}>{state}</Text>
                  ) : null}
                </View>
              );
            })
        )}
      </Card>

      <Card title="About verification">
        <Text style={styles.body}>
          The bundled Face Mesh goes through the EdgeFlow M1 registry with the M2 signed-manifest + artifact-integrity path and
          M3 runtime resolution (see the verification card). Packs downloaded from the catalog are verified by exact byte size and
          SHA-256 in the app before installation and only ExecuTorch .pte files are accepted; catalog packs are not signed yet, so
          Lens labels them as app-verified rather than EdgeFlow-trusted.
        </Text>
        <Pressable
          accessibilityRole="button"
          accessibilityLabel={showTechnical ? "Hide technical details" : "Show technical details"}
          onPress={() => setShowTechnical((value) => !value)}
          style={styles.linkButton}
        >
          <Text style={styles.linkText}>{showTechnical ? "Hide technical details" : "Show technical details"}</Text>
        </Pressable>
        {showTechnical ? (
          <View style={styles.technical}>
            <KeyValue label="Pack format" value="executorch.pte (float32, CPU)" />
            <KeyValue label="Bundled digest" value={`sha256 ${FACEMESH_MODEL.sha256}`} />
            <KeyValue label="Bundled contract" value={FACEMESH_MODEL.input} />
            <KeyValue label="Output" value={FACEMESH_MODEL.output} />
            <KeyValue label="Trust" value={FACEMESH_MODEL.trustStatus} tone="warn" />
            <KeyValue label="Runtime" value={FACEMESH_MODEL.runtime} />
          </View>
        ) : null}
      </Card>
    </View>
  );
}

const styles = StyleSheet.create({
  root: { gap: spacing.md },
  badgeRow: { flexDirection: "row", gap: 8, flexWrap: "wrap" },
  body: { color: colors.muted, fontSize: 12, lineHeight: 18 },
  footnote: { color: colors.faint, fontSize: 11, lineHeight: 16 },
  warnText: { color: colors.warn, fontSize: 12, lineHeight: 18 },
  includedHeader: { flexDirection: "row", alignItems: "center", justifyContent: "space-between", gap: 10 },
  modelName: { color: colors.text, fontSize: 14, fontWeight: "700", flex: 1 },
  modelDesc: { color: colors.muted, fontSize: 12, lineHeight: 18 },
  effectRow: { flexDirection: "row", gap: 8, flexWrap: "wrap" },
  effectChip: {
    paddingHorizontal: 10,
    paddingVertical: 5,
    borderRadius: 999,
    backgroundColor: colors.accentDark,
    borderWidth: 1,
    borderColor: "#1d6b58",
  },
  effectChipText: { color: colors.accent, fontSize: 11, fontWeight: "700" },
  verifyButton: {
    minHeight: 46,
    borderRadius: radius.sm,
    backgroundColor: colors.accentDark,
    borderWidth: 1,
    borderColor: colors.accent,
    alignItems: "center",
    justifyContent: "center",
    paddingHorizontal: 12,
  },
  verifyButtonText: { color: colors.accent, fontSize: 13, fontWeight: "700" },
  verifyRow: { flexDirection: "row", alignItems: "center", gap: 10 },
  steps: { gap: 8 },
  stepRow: { flexDirection: "row", alignItems: "flex-start", gap: 8 },
  stepMark: { fontSize: 13, fontWeight: "800", width: 14 },
  stepLabel: { color: colors.text, fontSize: 12, fontWeight: "700" },
  stepDetail: { color: colors.muted, fontSize: 10, lineHeight: 15 },
  catalogRow: {
    borderBottomWidth: StyleSheet.hairlineWidth,
    borderBottomColor: colors.border,
    paddingVertical: 10,
    gap: 4,
  },
  catalogMeta: { color: colors.muted, fontSize: 11 },
  catalogDesc: { color: colors.faint, fontSize: 11, lineHeight: 16 },
  statusLine: { color: colors.info, fontSize: 11, fontWeight: "600" },
  installButton: {
    marginTop: 6,
    minHeight: 40,
    borderRadius: radius.sm,
    backgroundColor: colors.accentDark,
    borderWidth: 1,
    borderColor: colors.accent,
    alignItems: "center",
    justifyContent: "center",
    paddingHorizontal: 12,
  },
  installButtonText: { color: colors.accent, fontSize: 12, fontWeight: "700" },
  deleteButton: {
    marginTop: 6,
    minHeight: 38,
    borderRadius: radius.sm,
    borderWidth: 1,
    borderColor: colors.danger,
    alignItems: "center",
    justifyContent: "center",
    paddingHorizontal: 12,
  },
  deleteButtonText: { color: colors.danger, fontSize: 12, fontWeight: "700" },
  linkButton: { paddingVertical: 8, minHeight: 36, justifyContent: "center" },
  linkText: { color: colors.info, fontSize: 12, fontWeight: "700" },
  technical: { backgroundColor: colors.surfaceRaised, borderRadius: radius.sm, paddingHorizontal: 10, paddingVertical: 6 },
});
