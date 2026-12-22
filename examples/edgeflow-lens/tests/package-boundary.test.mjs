import assert from "node:assert/strict";
import { readFileSync, existsSync, readdirSync } from "node:fs";
import { createRequire } from "node:module";
import test from "node:test";

const require = createRequire(import.meta.url);
const root = new URL("../", import.meta.url);
const pkg = JSON.parse(readFileSync(new URL("package.json", root), "utf8"));
const lock = JSON.parse(readFileSync(new URL("package-lock.json", root), "utf8"));
const app = JSON.parse(readFileSync(new URL("app.json", root), "utf8"));
const sdk = require("@harsimranjit/edgeflow-sdk");

test("installed dependency is the official registry package, not a local alias", () => {
  assert.equal(pkg.dependencies["@harsimranjit/edgeflow-sdk"], "2.2.0");
  const entry = lock.packages["node_modules/@harsimranjit/edgeflow-sdk"];
  assert.equal(entry.version, "2.2.0");
  assert.equal(entry.resolved, "https://registry.npmjs.org/@harsimranjit/edgeflow-sdk/-/edgeflow-sdk-2.2.0.tgz");
  assert.equal(
    entry.integrity,
    "sha512-sCCgOtsyz/whKtcpc/is1WfBx7p6vvktkOqUPIrTM89hmLjLo4QBik3ZDabMNJiZ/6phmGlcfOLwQ9/BKXuTJQ==",
  );
  assert.equal(existsSync(new URL("node_modules/@harsimranjit/edgeflow-sdk/package.json", root)), true);
});

test("published v2 surface is M0-only and M1-M10 are gated", () => {
  assert.equal(sdk.SDK_VERSION, "2.2.0");
  assert.equal(sdk.SURFACE_VERSION, "edgeflow.sdk.surface.v2");
  assert.equal(sdk.ABI_VERSION, 1);
  const rows = sdk.CAPABILITY_REPORT;
  assert.equal(rows.length, 11);
  assert.equal(rows.find((r) => r.milestone === "M0").binding, "verified");
  for (const row of rows.filter((r) => r.milestone !== "M0")) {
    assert.equal(row.binding, "gated", `${row.milestone} should be gated`);
  }
  for (const forbidden of [
    "ef_stream",
    "stream",
    "createStream",
    "camera",
    "installModel",
    "verifyModel",
    "resolveModel",
    "createSession",
    "submitPipeline",
    "telemetry",
    "createPredictorRegistry",
  ]) {
    assert.equal(forbidden in sdk, false, `unexpected public export ${forbidden}`);
  }
});

test("published 2.2.0 tarball ships the iOS native reference module and Expo plugin, but no Android module", () => {
  const sdkRoot = new URL("node_modules/@harsimranjit/edgeflow-sdk/", root);
  const files = readdirSync(sdkRoot, { recursive: true }).map(String);
  assert.equal(files.some((f) => f.endsWith("EdgeFlowCameraView.mm")), true);
  assert.equal(files.some((f) => f.endsWith("EdgeFlowModule.mm")), true);
  assert.equal(files.some((f) => f.includes("native/ios/assets/facemesh.pte")), true);
  assert.equal(existsSync(new URL("app.plugin.js", sdkRoot)), true);
  assert.equal(files.some((f) => /android|\.kt$|\.java$/i.test(f)), false);
});

test("app resolves EdgeFlow from installed node_modules and never calls private native APIs", () => {
  const sdkSource = readFileSync(new URL("src/edgeflow/sdk.ts", root), "utf8");
  assert.match(sdkSource, /from "@harsimranjit\/edgeflow-sdk"/);
  assert.equal(sdkSource.includes("file:"), false);
  assert.equal(sdkSource.includes("@harsimranjit2004"), false);
  for (const file of ["src/edgeflow/photoAnalyze.ts", "src/screens/CameraScreen.tsx", "src/edgeflow/galleryStore.ts"]) {
    const source = readFileSync(new URL(file, root), "utf8");
    // No direct C symbol calls, no undocumented native-module method access.
    assert.equal(/\bef_[a-z_]+\(/.test(source), false, `${file} must not call C ABI symbols`);
    assert.equal(source.includes("NativeModules"), false, `${file} must not reach into NativeModules`);
  }
});

test("app identity is EdgeFlow Lens with the SDK Expo config plugin", () => {
  assert.equal(app.expo.name, "EdgeFlow Lens");
  assert.equal(app.expo.slug, "edgeflow-lens");
  assert.equal(app.expo.ios.bundleIdentifier, "com.harsimranjit.edgeflowlens");
  assert.deepEqual(app.expo.plugins, ["./plugins/withLensCameraCopy", "@harsimranjit/edgeflow-sdk"]);
});

test("photo pipeline dependencies are pinned exact versions", () => {
  assert.equal(pkg.dependencies["expo-image-manipulator"], "~58.0.16");
  assert.equal(pkg.dependencies["jpeg-js"], "0.4.4");
  assert.equal(pkg.dependencies["react-native-view-shot"], "6.1.1");
});

test("photo analysis code never logs or uploads image content", () => {
  for (const file of [
    "src/edgeflow/photoAnalyze.ts",
    "src/edgeflow/photoMath.js",
    "src/edgeflow/pickPhoto.ts",
    "src/edgeflow/galleryStore.ts",
  ]) {
    const source = readFileSync(new URL(file, root), "utf8");
    assert.equal(/\bconsole\.(log|warn|error|debug)\b/.test(source), false, `${file} must not log`);
    assert.equal(/https?:\/\//.test(source), false, `${file} must not reference network endpoints`);
    assert.equal(/fetch\(/.test(source), false, `${file} must not upload`);
  }
});
