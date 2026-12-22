import React, { useEffect, useState } from "react";
import { ActivityIndicator, FlatList, Image, Pressable, StyleSheet, Text, View } from "react-native";
import * as Sharing from "expo-sharing";
import { Badge, Button, Card } from "../components/Ui";
import { deleteGalleryItem, galleryStorageBytes, listGallery, saveToGallery, type GalleryItem } from "../edgeflow/galleryStore";
import { pickFromLibrary, takePhoto } from "../edgeflow/pickPhoto";
import { colors, radius, spacing } from "../theme";

export function GalleryScreen() {
  const [items, setItems] = useState<GalleryItem[] | null>(null);
  const [storage, setStorage] = useState<number>(0);
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState<string | null>(null);

  async function refresh() {
    const [list, bytes] = await Promise.all([listGallery(), galleryStorageBytes()]);
    setItems(list);
    setStorage(bytes);
  }

  useEffect(() => {
    void refresh();
  }, []);

  async function add(source: "library" | "camera") {
    setError(null);
    setBusy(true);
    try {
      const outcome = source === "library" ? await pickFromLibrary() : await takePhoto();
      if (outcome.status === "denied") {
        setError(outcome.message);
        return;
      }
      if (outcome.status === "cancelled") return;
      await saveToGallery(outcome.photo.uri, "photo");
      await refresh();
    } catch (caught) {
      setError(caught instanceof Error ? caught.message : String(caught));
    } finally {
      setBusy(false);
    }
  }

  async function share(item: GalleryItem) {
    setError(null);
    try {
      if (!(await Sharing.isAvailableAsync())) {
        setError("Sharing is not available on this device.");
        return;
      }
      await Sharing.shareAsync(item.uri, {
        mimeType: item.name.endsWith(".png") ? "image/png" : "image/jpeg",
        dialogTitle: "Share from EdgeFlow Lens",
      });
    } catch (caught) {
      setError(caught instanceof Error ? caught.message : String(caught));
    }
  }

  async function remove(item: GalleryItem) {
    setError(null);
    try {
      await deleteGalleryItem(item.uri);
      await refresh();
    } catch (caught) {
      setError(caught instanceof Error ? caught.message : String(caught));
    }
  }

  return (
    <View style={styles.root}>
      <Card
        title="Your Gallery"
        subtitle="Photos you add and creations you save live only in this app's private storage on this phone."
      >
        <View style={styles.row}>
          <View style={{ flex: 1 }}>
            <Button
              title={busy ? "Adding…" : "Add from library"}
              onPress={() => void add("library")}
              disabled={busy}
              accessibilityLabel="Add a photo from the library"
            />
          </View>
          <View style={{ flex: 1 }}>
            <Button
              title="Take photo"
              variant="secondary"
              onPress={() => void add("camera")}
              disabled={busy}
              accessibilityLabel="Take a photo into the gallery"
            />
          </View>
        </View>
        <View style={styles.row}>
          <Badge label={`${items?.length ?? 0} items`} tone="neutral" />
          <Badge label={`${(storage / 1024 / 1024).toFixed(1)} MB on device`} tone="neutral" />
          <Badge label="no cloud sync" tone="ok" />
        </View>
        {error ? <Text style={styles.error}>{error}</Text> : null}
      </Card>

      {items == null ? (
        <Card>
          <View style={styles.busyRow}>
            <ActivityIndicator color={colors.accent} />
            <Text style={styles.muted}>Loading your gallery…</Text>
          </View>
        </Card>
      ) : items.length === 0 ? (
        <Card title="Nothing here yet">
          <Text style={styles.muted}>
            Add a photo from your library, take one, or save a Face Effects Studio creation to see it here. Items stay on this device
            and can be shared or deleted at any time.
          </Text>
        </Card>
      ) : (
        <FlatList
          data={items}
          keyExtractor={(item) => item.name}
          numColumns={2}
          scrollEnabled={false}
          columnWrapperStyle={{ gap: spacing.sm }}
          contentContainerStyle={{ gap: spacing.sm }}
          renderItem={({ item }) => (
            <View style={styles.tile}>
              <Image source={{ uri: item.uri }} style={styles.image} resizeMode="cover" accessibilityLabel="Gallery photo" />
              <View style={styles.tileMeta}>
                <View style={styles.tileBadge}>
                  <Badge label={item.kind === "creation" ? "Edited" : "Photo"} tone={item.kind === "creation" ? "ok" : "neutral"} />
                </View>
                <Text style={styles.meta}>{new Date(item.createdAt).toLocaleString()}</Text>
              </View>
              <View style={styles.tileActions}>
                <Pressable
                  accessibilityRole="button"
                  accessibilityLabel="Share this item"
                  onPress={() => void share(item)}
                  style={styles.action}
                >
                  <Text style={styles.actionText}>Share</Text>
                </Pressable>
                <Pressable
                  accessibilityRole="button"
                  accessibilityLabel="Delete this item"
                  onPress={() => void remove(item)}
                  style={styles.action}
                >
                  <Text style={[styles.actionText, { color: colors.danger }]}>Delete</Text>
                </Pressable>
              </View>
            </View>
          )}
        />
      )}
    </View>
  );
}

const styles = StyleSheet.create({
  root: { gap: spacing.md },
  row: { flexDirection: "row", gap: spacing.sm, flexWrap: "wrap" },
  busyRow: { flexDirection: "row", alignItems: "center", gap: 12 },
  muted: { color: colors.muted, fontSize: 12, lineHeight: 18 },
  error: { color: colors.warn, fontSize: 12, lineHeight: 18 },
  tile: {
    flex: 1,
    backgroundColor: colors.surface,
    borderRadius: radius.md,
    borderWidth: 1,
    borderColor: colors.border,
    overflow: "hidden",
  },
  image: { width: "100%", aspectRatio: 1, backgroundColor: colors.cameraOff },
  tileMeta: { paddingHorizontal: 8, paddingTop: 8, gap: 4 },
  tileBadge: { alignItems: "flex-start" },
  meta: { color: colors.faint, fontSize: 10 },
  tileActions: { flexDirection: "row", justifyContent: "space-around", paddingVertical: 8 },
  action: { paddingHorizontal: 10, paddingVertical: 8, minHeight: 36, justifyContent: "center" },
  actionText: { color: colors.info, fontSize: 12, fontWeight: "700" },
});
