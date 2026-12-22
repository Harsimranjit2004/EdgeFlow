// Local gallery of user photos and EdgeFlow Lens creations. Everything lives in the
// app's private Documents/lens/gallery directory; nothing leaves the device unless the
// user explicitly shares an item.
import * as FileSystem from "expo-file-system/legacy";

export type GalleryKind = "photo" | "creation";

export interface GalleryItem {
  uri: string;
  name: string;
  kind: GalleryKind;
  createdAt: number;
  size: number;
}

const galleryDirectory = (): string => {
  if (!FileSystem.documentDirectory) throw new Error("app document directory unavailable");
  return `${FileSystem.documentDirectory}lens/gallery/`;
};

export async function ensureGalleryDirectory(): Promise<string> {
  const dir = galleryDirectory();
  await FileSystem.makeDirectoryAsync(dir, { intermediates: true }).catch(() => undefined);
  return dir;
}

function extensionOf(uri: string, fallback: string): string {
  const match = /\.([a-zA-Z0-9]+)(?:\?.*)?$/.exec(uri);
  const ext = match ? match[1].toLowerCase() : fallback;
  return ext === "jpeg" ? "jpg" : ext;
}

export async function saveToGallery(sourceUri: string, kind: GalleryKind): Promise<GalleryItem> {
  const dir = await ensureGalleryDirectory();
  const createdAt = Date.now();
  const name = `${kind}-${createdAt}.${extensionOf(sourceUri, kind === "creation" ? "png" : "jpg")}`;
  const uri = `${dir}${name}`;
  await FileSystem.copyAsync({ from: sourceUri, to: uri });
  const info = await FileSystem.getInfoAsync(uri);
  return { uri, name, kind, createdAt, size: info.exists && typeof info.size === "number" ? info.size : 0 };
}

export async function listGallery(): Promise<GalleryItem[]> {
  const dir = await ensureGalleryDirectory();
  const names = await FileSystem.readDirectoryAsync(dir).catch(() => []);
  const items: GalleryItem[] = [];
  for (const name of names) {
    const match = /^(photo|creation)-(\d+)\.(jpe?g|png)$/i.exec(name);
    if (!match) continue;
    const uri = `${dir}${name}`;
    const info = await FileSystem.getInfoAsync(uri);
    if (!info.exists) continue;
    items.push({
      uri,
      name,
      kind: match[1] === "creation" ? "creation" : "photo",
      createdAt: Number(match[2]),
      size: typeof info.size === "number" ? info.size : 0,
    });
  }
  return items.sort((a, b) => b.createdAt - a.createdAt);
}

export async function deleteGalleryItem(uri: string): Promise<void> {
  await FileSystem.deleteAsync(uri, { idempotent: true });
}

export async function galleryStorageBytes(): Promise<number> {
  const items = await listGallery();
  return items.reduce((total, item) => total + item.size, 0);
}
