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
  assert.equal(pkg.dependencies["@harsimranjit/edgeflow-sdk"], "2.5.0");
  const entry = lock.packages["node_modules/@harsimranjit/edgeflow-sdk"];
  assert.equal(entry.version, "2.5.0");
  assert.equal(entry.resolved, "https://registry.npmjs.org/@harsimranjit/edgeflow-sdk/-/edgeflow-sdk-2.5.0.tgz");
  assert.equal(entry.integrity, "sha512-w3bigg0T8N2boxbSfHtvf2ae/wDThc/oI5DfffVEeyDRunqxTWPE3NSJuPSINr+sqWEtBh1BRkQ8yd4+yFoqCA==");
  assert.equal(existsSync(new URL("node_modules/@harsimranjit/edgeflow-sdk/package.json", root)), true);
});

test("published v2.5 surface binds M0-M10 through EdgeFlowModel and EdgeFlowRuntime", () => {
  assert.equal(sdk.SDK_VERSION, "2.5.0");
  assert.equal(sdk.SURFACE_VERSION, "edgeflow.sdk.surface.v2");
  assert.equal(sdk.ABI_VERSION, 1);
  const rows = sdk.CAPABILITY_REPORT;
  assert.equal(rows.length, 11);
  for (const row of rows) {
    assert.equal(row.status, "verified", `${row.milestone} should be verified`);
    assert.equal(row.binding, "verified", `${row.milestone} binding should be verified`);
    assert.equal(row.cAbi, "verified");
  }
  for (const name of [
    "openModelRegistry",
    "openTrustStore",
    "probeRuntimeCapabilities",
    "openSessionManager",
    "openScheduler",
    "compilePipeline",
    "openTelemetry",
    "openPredictorRegistry",
    "openReliabilityEngine",
    "openStream",
    "EdgeFlowSessionManager",
    "EdgeFlowScheduler",
    "EdgeFlowPipelinePlan",
    "EdgeFlowTelemetry",
    "EdgeFlowPredictorRegistry",
    "EdgeFlowReliabilityEngine",
    "EdgeFlowStream",
  ]) {
    assert.equal(name in sdk, true, `expected public export ${name}`);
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

test("published 2.5.0 tarball ships the iOS native modules (M0/M1-M3/M4-M10) and Expo plugin, but no Android module", () => {
  const sdkRoot = new URL("node_modules/@harsimranjit/edgeflow-sdk/", root);
  const files = readdirSync(sdkRoot, { recursive: true }).map(String);
  assert.equal(files.some((f) => f.endsWith("EdgeFlowCameraView.mm")), true);
  assert.equal(files.some((f) => f.endsWith("EdgeFlowModule.mm")), true);
  assert.equal(files.some((f) => f.endsWith("EdgeFlowModelModule.mm")), true);
  assert.equal(files.some((f) => f.endsWith("EdgeFlowRuntimeModule.mm")), true);
  assert.equal(files.some((f) => f.endsWith("EdgeFlowBridge.h")), true);
  assert.equal(files.some((f) => f.includes("native/ios/assets/facemesh.pte")), true);
  assert.equal(files.some((f) => f.includes("native/ios/runtime/iphoneos/libedgeflow_runtime.a")), true);
  assert.equal(existsSync(new URL("app.plugin.js", sdkRoot)), true);
  assert.equal(files.some((f) => /android|\.kt$|\.java$/i.test(f)), false);
});

test("EdgeFlow Lens model verification uses only public SDK exports and never logs or uploads", () => {
  const source = readFileSync(new URL("src/edgeflow/modelCheck.ts", root), "utf8");
  assert.match(source, /from "@harsimranjit\/edgeflow-sdk"/);
  assert.equal(source.includes("NativeModules"), false);
  assert.equal(/\bconsole\.(log|warn|error|debug)\b/.test(source), false);
  assert.equal(/https?:\/\//.test(source), false);
  assert.equal(/\bfetch\(/.test(source), false);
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
