import * as Crypto from "expo-crypto";
import * as FileSystem from "expo-file-system/legacy";

export interface CatalogModel {
  modelId: string;
  displayName: string;
  description: string;
  task: string;
  status: string;
  artifactSize?: number;
  sha256?: string;
  downloadUrl?: string | null;
  format: string;
  license: { spdx: string; name: string };
}

const B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

function decodeBase64(text: string): Uint8Array {
  const clean = text.replace(/=+$/, "");
  const out = new Uint8Array(Math.floor((clean.length * 3) / 4));
  let buffer = 0, bits = 0, idx = 0;
  for (let i = 0; i < clean.length; i += 1) {
    const value = B64.indexOf(clean[i]);
    if (value < 0) throw new Error("invalid base64 model data");
    buffer = (buffer << 6) | value;
    bits += 6;
    if (bits >= 8) { bits -= 8; out[idx] = (buffer >> bits) & 0xff; idx += 1; }
  }
  return out.subarray(0, idx);
}

function toHex(buffer: ArrayBuffer): string {
  return Array.from(new Uint8Array(buffer)).map((b) => b.toString(16).padStart(2, "0")).join("");
}

export function modelsDirectory(): string {
  if (!FileSystem.documentDirectory) throw new Error("app document directory unavailable");
  return `${FileSystem.documentDirectory}models/`;
}

export async function ensureModelsDirectory(): Promise<string> {
  const dir = modelsDirectory();
  await FileSystem.makeDirectoryAsync(dir, { intermediates: true }).catch(() => undefined);
  return dir;
}

export async function isInstalled(modelId: string): Promise<boolean> {
  const path = `${modelsDirectory()}${modelId}.pte`;
  const info = await FileSystem.getInfoAsync(path);
  return info.exists;
}

export async function installPack(
  model: CatalogModel,
  catalogUrl: string,
  onStatus?: (status: string) => void,
): Promise<{ path: string; sha256: string }> {
  if (model.status !== "available" || !model.downloadUrl || !model.sha256) {
    throw new Error(`model artifact not available (${model.status})`);
  }
  if (model.format !== "executorch.pte") throw new Error(`unsupported model format: ${model.format}`);
  const dir = await ensureModelsDirectory();
  const tmp = `${dir}${model.modelId.replace(/[^a-z0-9_.-]/gi, "_")}.part`;
  const dest = `${dir}${model.modelId.split(".").pop()}.pte`;
  onStatus?.("downloading");
  try {
    await FileSystem.deleteAsync(tmp, { idempotent: true });
    const url = `${catalogUrl.replace(/\/$/, "")}${model.downloadUrl}`;
    const result = await FileSystem.downloadAsync(url, tmp);
    if (result.status !== 200) throw new Error(`download HTTP ${result.status}`);
    onStatus?.("verifying");
    const info = await FileSystem.getInfoAsync(tmp);
    if (!info.exists || info.size !== model.artifactSize) {
      throw new Error(`size mismatch: expected ${model.artifactSize}, got ${info.exists ? info.size : "missing"}`);
    }
    const base64 = await FileSystem.readAsStringAsync(tmp, { encoding: FileSystem.EncodingType.Base64 });
    const decoded = decodeBase64(base64);
    const aligned = new Uint8Array(decoded.length);
    aligned.set(decoded);
    const digest = toHex(await Crypto.digest(Crypto.CryptoDigestAlgorithm.SHA256, aligned.buffer as ArrayBuffer));
    if (digest.toLowerCase() !== model.sha256.toLowerCase()) {
      throw new Error(`sha256 mismatch: expected ${model.sha256}, got ${digest}`);
    }
    await FileSystem.moveAsync({ from: tmp, to: dest });
    onStatus?.("installed");
    return { path: dest, sha256: digest };
  } catch (error) {
    await FileSystem.deleteAsync(tmp, { idempotent: true }).catch(() => undefined);
    onStatus?.("failed");
    throw error;
  }
}

export function modelFileName(modelId: string): string {
  return `${modelId.split(".").pop() ?? modelId}.pte`;
}

export async function uninstallPack(modelId: string): Promise<void> {
  const path = `${modelsDirectory()}${modelFileName(modelId)}`;
  await FileSystem.deleteAsync(path, { idempotent: true });
}

export async function installedStorageBytes(): Promise<number> {
  const dir = await ensureModelsDirectory();
  const names = await FileSystem.readDirectoryAsync(dir).catch(() => []);
  let total = 0;
  for (const name of names) {
    if (!name.endsWith(".pte")) continue;
    const info = await FileSystem.getInfoAsync(`${dir}${name}`);
    if (info.exists && typeof info.size === "number") total += info.size;
  }
  return total;
}
