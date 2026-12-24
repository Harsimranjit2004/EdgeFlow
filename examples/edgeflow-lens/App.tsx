import { StatusBar } from "expo-status-bar";
import React, { useEffect, useState } from "react";
import * as FileSystem from "expo-file-system/legacy";
import { Platform, Pressable, SafeAreaView, ScrollView, StyleSheet, Text, View } from "react-native";
import { CameraScreen } from "./src/screens/CameraScreen";
import { DiscoverScreen } from "./src/screens/DiscoverScreen";
import { CreateScreen } from "./src/screens/CreateScreen";
import { GalleryScreen } from "./src/screens/GalleryScreen";
import { ModelScreen } from "./src/screens/ModelScreen";
import { DiagnosticsScreen } from "./src/screens/DiagnosticsScreen";
import { colors, spacing } from "./src/theme";
import { verifyBundledFaceMesh } from "./src/edgeflow/modelCheck";

type Tab = "camera" | "discover" | "create" | "gallery" | "models";

const TABS: { id: Tab; label: string; glyph: string; hint: string }[] = [
  { id: "camera", label: "Camera", glyph: "◉", hint: "Live AR camera with on-device face effects" },
  { id: "discover", label: "Discover", glyph: "✦", hint: "Photo Coach and visual tools" },
  { id: "create", label: "Create", glyph: "✎", hint: "Face effects studio" },
  { id: "gallery", label: "Gallery", glyph: "▦", hint: "Your local gallery" },
  { id: "models", label: "Models", glyph: "◈", hint: "Effects and models store" },
];

// Dev/evidence aid: an exact build can open on another tab for screenshots. Default is Camera.
const ENV_TAB = process.env.EXPO_PUBLIC_LENS_INITIAL_TAB;
const INITIAL_TAB: Tab = TABS.some((item) => item.id === ENV_TAB) ? (ENV_TAB as Tab) : "camera";
const INITIAL_SETTINGS = process.env.EXPO_PUBLIC_LENS_INITIAL_SETTINGS === "1";

const TAB_TITLES: Record<Exclude<Tab, "camera">, string> = {
  discover: "Discover",
  create: "Create",
  gallery: "Gallery",
  models: "Effects & Models",
};

export default function App() {
  const [tab, setTab] = useState<Tab>(INITIAL_TAB);
  const [settingsOpen, setSettingsOpen] = useState(INITIAL_SETTINGS);

  // Dev/evidence aid: exact builds with EXPO_PUBLIC_LENS_EVIDENCE_VERIFY=1 run the
  // M1/M2/M3 verification at launch (whichever tab opens) and write the result JSON
  // into the app container so device evidence does not depend on a tap.
  useEffect(() => {
    if (process.env.EXPO_PUBLIC_LENS_EVIDENCE_VERIFY !== "1") return;
    (async () => {
      const documentDir = FileSystem.documentDirectory;
      if (!documentDir) return;
      const modelsPath = `${decodeURIComponent(documentDir.replace(/^file:\/\//, ""))}models/`;
      let payload: unknown;
      try {
        payload = await verifyBundledFaceMesh(modelsPath, Math.floor(Date.now() / 1000));
      } catch (error) {
        payload = { error: error instanceof Error ? error.message : String(error) };
      }
      await FileSystem.writeAsStringAsync(`${documentDir}models/verification-result.json`, JSON.stringify(payload, null, 2)).catch(
        () => undefined,
      );
    })();
  }, []);

  function selectTab(next: Tab) {
    setSettingsOpen(false);
    setTab(next);
  }

  return (
    <SafeAreaView style={styles.safe}>
      <StatusBar style="light" />

      {tab === "camera" ? (
        <View style={styles.cameraWrap}>
          <CameraScreen />
        </View>
      ) : (
        <>
          <View style={styles.header}>
            <Text style={styles.headerTitle}>{settingsOpen ? "Settings" : TAB_TITLES[tab]}</Text>
            <Pressable
              accessibilityRole="button"
              accessibilityLabel={settingsOpen ? "Close settings" : "Open settings and diagnostics"}
              onPress={() => setSettingsOpen((value) => !value)}
              style={({ pressed }) => [styles.gearButton, pressed && { opacity: 0.7 }]}
            >
              <Text style={styles.gearText}>{settingsOpen ? "Done" : "⚙"}</Text>
            </Pressable>
          </View>

          <ScrollView contentContainerStyle={styles.scroll} showsVerticalScrollIndicator={false}>
            {settingsOpen ? (
              <DiagnosticsScreen />
            ) : tab === "discover" ? (
              <DiscoverScreen />
            ) : tab === "create" ? (
              <CreateScreen />
            ) : tab === "gallery" ? (
              <GalleryScreen />
            ) : (
              <ModelScreen />
            )}
            <Text style={styles.footerNote}>
              On-device processing · no cloud inference · no face identification · no emotion labels
            </Text>
          </ScrollView>
        </>
      )}

      <View style={styles.tabBar} accessibilityRole="tablist">
        {TABS.map((item) => {
          const selected = tab === item.id;
          return (
            <Pressable
              key={item.id}
              accessibilityRole="tab"
              accessibilityLabel={`${item.label} tab. ${item.hint}`}
              accessibilityState={{ selected }}
              onPress={() => selectTab(item.id)}
              style={({ pressed }) => [styles.tab, pressed && { opacity: 0.8 }]}
            >
              <Text style={[styles.tabGlyph, selected && styles.tabLabelSelected]}>{item.glyph}</Text>
              <Text style={[styles.tabLabel, selected && styles.tabLabelSelected]}>{item.label}</Text>
              <View style={[styles.tabIndicator, selected && styles.tabIndicatorSelected]} />
            </Pressable>
          );
        })}
      </View>
    </SafeAreaView>
  );
}

const styles = StyleSheet.create({
  safe: { flex: 1, backgroundColor: colors.bg },
  cameraWrap: { flex: 1, backgroundColor: colors.cameraOff },
  header: {
    paddingHorizontal: spacing.lg,
    paddingTop: spacing.sm,
    paddingBottom: spacing.sm,
    flexDirection: "row",
    alignItems: "center",
    gap: 10,
    borderBottomWidth: StyleSheet.hairlineWidth,
    borderBottomColor: colors.border,
  },
  headerTitle: { color: colors.text, fontSize: 24, fontWeight: "800", letterSpacing: -0.4, flex: 1 },
  gearButton: {
    minWidth: 52,
    minHeight: 44,
    paddingHorizontal: 10,
    alignItems: "center",
    justifyContent: "center",
    borderRadius: 12,
    backgroundColor: colors.surface,
    borderWidth: 1,
    borderColor: colors.border,
  },
  gearText: { color: colors.text, fontSize: 15, fontWeight: "700" },
  scroll: { padding: spacing.lg, paddingBottom: 112, gap: spacing.md },
  footerNote: { color: colors.faint, fontSize: 10, lineHeight: 15, textAlign: "center", marginTop: 4 },
  tabBar: {
    position: "absolute",
    left: 0,
    right: 0,
    bottom: 0,
    flexDirection: "row",
    backgroundColor: "rgba(10, 15, 22, 0.96)",
    borderTopWidth: 1,
    borderTopColor: colors.border,
    paddingTop: 8,
    paddingBottom: Platform.OS === "android" ? 54 : 24,
    paddingHorizontal: spacing.sm,
  },
  tab: { flex: 1, alignItems: "center", justifyContent: "center", minHeight: 52, gap: 3 },
  tabGlyph: { color: colors.faint, fontSize: 15, fontWeight: "700" },
  tabLabel: { color: colors.faint, fontSize: 11, fontWeight: "700" },
  tabLabelSelected: { color: colors.accent },
  tabIndicator: { width: 20, height: 3, borderRadius: 999, backgroundColor: "transparent" },
  tabIndicatorSelected: { backgroundColor: colors.accent },
});
