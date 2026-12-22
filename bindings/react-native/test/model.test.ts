// Host tests for the M1/M2/M3 model, trust and runtime facade (EdgeFlowModel native module).
// A scripted fake native module exercises handle ownership, JSON marshalling, error mapping
// and local closed-handle enforcement without react-native or a device.
import test from "node:test";
import assert from "node:assert/strict";
import {
  EdgeFlowError,
  EdgeFlowModelRegistry,
  EdgeFlowTrustStore,
  EdgeFlowStatus,
  MODEL_STATE,
  MODEL_VERDICT,
  TRUST_VERDICT,
  finalizeRuntimeCapabilities,
  isRuntimeCapabilitiesStale,
  modelManifestDigest,
  openModelRegistry,
  openTrustStore,
  probeRuntimeCapabilities,
  serializeRuntimeCapabilities,
  signedManifestPayload,
  verifyEd25519,
  verifyFileIntegrity,
  wrapEdgeFlowModelNative,
} from "../src/index";
import type {
  ModelManifest,
  ModelRecord,
  NativeEdgeFlowModelModule,
  RuntimeCapabilities,
  RuntimeResolution,
  SignedManifest,
} from "../src/index";

const MANIFEST: ModelManifest = {
  modelId: "org.edgeflow.facemesh",
  version: 1,
  variant: "fp32",
  precision: "fp32",
  backend: "cpu",
  license: "Apache-2.0",
  artifacts: [
    {
      path: "facemesh.pte",
      sizeBytes: 2470068,
      sha256: "01a62af25f9038801edf65e5433348b83d0f40359e4c800114d9fa70e3b2ee8a",
    },
  ],
  input: { dtype: "float32", rank: 4, dims: [1, 3, 192, 192] },
  output: { dtype: "float32", rank: 2, dims: [1, 1405] },
  constraints: {
    format: "pte",
    minAbiVersion: 1,
    runtime: { major: 1, minor: 5, patch: 0 },
    runtimeId: "executorch",
    requiredPrecision: "fp32",
    requiredBackend: "cpu",
  },
};

const RECORD: ModelRecord = {
  modelId: "org.edgeflow.facemesh",
  version: 1,
  variant: "fp32",
  manifestDigest: "aa".repeat(32),
  artifactSha256: MANIFEST.artifacts[0].sha256,
  artifactBytes: 2470068,
  artifactCount: 1,
  state: MODEL_STATE.installed,
  active: true,
  activeGeneration: 1,
  precision: "fp32",
  backend: "cpu",
  quality: "",
};

class FakeModelNative implements NativeEdgeFlowModelModule {
  calls: Array<{ method: string; args: unknown[] }> = [];
  rejectWith: { code: number; message: string } | null = null;
  destroyedRegistries: number[] = [];
  destroyedStores: number[] = [];
  createdIndex = 0;

  private record(method: string, args: unknown[]): void {
    this.calls.push({ method, args });
    if (this.rejectWith) {
      const failure = this.rejectWith;
      this.rejectWith = null;
      throw failure;
    }
  }

  async modelManifestDigest(manifestJson: string): Promise<string> {
    this.record("modelManifestDigest", [manifestJson]);
    return "aa".repeat(32);
  }
  async modelRegistryCreate(storageRoot: string, quotaBytes: number): Promise<number> {
    this.record("modelRegistryCreate", [storageRoot, quotaBytes]);
    this.createdIndex += 1;
    return 100 + this.createdIndex;
  }
  async modelRegistryDestroy(handle: number): Promise<void> {
    this.record("modelRegistryDestroy", [handle]);
    this.destroyedRegistries.push(handle);
  }
  async modelRegister(handle: number, manifestJson: string): Promise<string> {
    this.record("modelRegister", [handle, manifestJson]);
    return JSON.stringify(RECORD);
  }
  async modelCatalogDiscover(handle: number, manifestJson: string, sourceRef: string): Promise<string> {
    this.record("modelCatalogDiscover", [handle, manifestJson, sourceRef]);
    return JSON.stringify({ ...RECORD, state: MODEL_STATE.remoteOnly, active: false });
  }
  async modelLookup(handle: number, modelId: string, version: number, variant: string): Promise<string> {
    this.record("modelLookup", [handle, modelId, version, variant]);
    return JSON.stringify(RECORD);
  }
  async modelList(handle: number, includeRemoteOnly: boolean): Promise<string> {
    this.record("modelList", [handle, includeRemoteOnly]);
    return JSON.stringify({ records: [RECORD], total: 1 });
  }
  async modelImportFile(handle: number, manifestJson: string, snapshotJson: string | null, sourcePath: string): Promise<string> {
    this.record("modelImportFile", [handle, manifestJson, snapshotJson, sourcePath]);
    return JSON.stringify(RECORD);
  }
  async modelActivate(handle: number, modelId: string, version: number, variant: string, expectedGeneration: number): Promise<number> {
    this.record("modelActivate", [handle, modelId, version, variant, expectedGeneration]);
    return 7;
  }
  async modelAcquireLease(handle: number, modelId: string, version: number, variant: string): Promise<string> {
    this.record("modelAcquireLease", [handle, modelId, version, variant]);
    return JSON.stringify({ lease: 55, record: RECORD });
  }
  async modelLeaseRelease(lease: number): Promise<void> {
    this.record("modelLeaseRelease", [lease]);
  }
  async modelRollback(handle: number, modelId: string, targetVersion: number, variant: string, expectedGeneration: number): Promise<number> {
    this.record("modelRollback", [handle, modelId, targetVersion, variant, expectedGeneration]);
    return 8;
  }
  async modelRemove(handle: number, modelId: string, version: number, variant: string, allowDeactivate: boolean): Promise<void> {
    this.record("modelRemove", [handle, modelId, version, variant, allowDeactivate]);
  }
  async modelCacheStats(handle: number): Promise<string> {
    this.record("modelCacheStats", [handle]);
    return JSON.stringify({
      quotaBytes: 0, uniqueBytes: 2470068, evictableBytes: 0, orphanBlobBytes: 0,
      totalRecords: 1, installedRecords: 1, pinnedRecords: 0, evictableRecords: 0, orphanBlobs: 0,
    });
  }
  async modelCacheSetQuota(handle: number, quotaBytes: number): Promise<void> {
    this.record("modelCacheSetQuota", [handle, quotaBytes]);
  }
  async modelCacheEvict(handle: number, targetMaxBytes: number): Promise<number> {
    this.record("modelCacheEvict", [handle, targetMaxBytes]);
    return 0;
  }
  async modelRegistryReconcile(handle: number): Promise<string> {
    this.record("modelRegistryReconcile", [handle]);
    return JSON.stringify({
      transientRecovered: 0, integrityQuarantined: 0, quarantinedTotal: 0,
      activePointersCleared: 0, orphanStagingRemoved: 0, orphanBlobsFound: 0, corruptMetadata: 0,
    });
  }
  async modelCheckCompatible(handle: number, modelId: string, version: number, variant: string, snapshotJson: string): Promise<string> {
    this.record("modelCheckCompatible", [handle, modelId, version, variant, snapshotJson]);
    return JSON.stringify({
      modelId, version, variant, manifestDigest: "aa".repeat(32), state: MODEL_STATE.installed,
      verdict: MODEL_VERDICT.compatible, reasons: 0, detail: "", source: "test", confidence: 100,
      precision: "fp32", backend: "cpu", quality: "",
    });
  }
  async modelDiscoverCompatible(handle: number, snapshotJson: string): Promise<string> {
    this.record("modelDiscoverCompatible", [handle, snapshotJson]);
    return JSON.stringify({ results: [], total: 0 });
  }
  async trustSignedPayload(signedManifestJson: string): Promise<string> {
    this.record("trustSignedPayload", [signedManifestJson]);
    return "edgeflow.signed.manifest.v1\n";
  }
  async trustVerifyEd25519(publicKeyHex: string, messageBase64: string, signatureHex: string): Promise<boolean> {
    this.record("trustVerifyEd25519", [publicKeyHex, messageBase64, signatureHex]);
    return true;
  }
  async trustStoreCreate(storageRoot: string, keysJson: string, minSignatures: number, maxClockSkewSeconds: number): Promise<number> {
    this.record("trustStoreCreate", [storageRoot, keysJson, minSignatures, maxClockSkewSeconds]);
    return 200 + this.createdIndex++;
  }
  async trustStoreDestroy(store: number): Promise<void> {
    this.record("trustStoreDestroy", [store]);
    this.destroyedStores.push(store);
  }
  async trustStoreUpdateRoots(store: number, keysJson: string, minSignatures: number): Promise<void> {
    this.record("trustStoreUpdateRoots", [store, keysJson, minSignatures]);
  }
  async trustStoreResetState(store: number, approved: boolean): Promise<string> {
    this.record("trustStoreResetState", [store, approved]);
    return JSON.stringify({ prevMetadataVersion: 0, prevRollbackEpoch: 0 });
  }
  async trustStoreGetState(store: number, publisherId: string): Promise<string> {
    this.record("trustStoreGetState", [store, publisherId]);
    return JSON.stringify({
      publisherId, metadataVersion: 0, rollbackEpoch: 0, lastObservedTime: 0, metadataDigest: "",
    });
  }
  async trustVerifyManifest(store: number, signedManifestJson: string, nowUnix: number): Promise<string> {
    this.record("trustVerifyManifest", [store, signedManifestJson, nowUnix]);
    return JSON.stringify({
      verdict: TRUST_VERDICT.trusted, publisherId: "org.edgeflow", keyId: "k1",
      manifestDigest: "aa".repeat(32), metadataDigest: "bb".repeat(32),
      metadataVersion: 1, rollbackEpoch: 1, issuedAt: 1, expiresAt: 2,
      validSignatures: 1, requiredSignatures: 1, reason: "",
    });
  }
  async integrityVerifyFile(path: string, expectedSize: number, expectedSha256: string): Promise<string> {
    this.record("integrityVerifyFile", [path, expectedSize, expectedSha256]);
    return JSON.stringify({
      expectedSize, actualSize: expectedSize, expectedSha256, actualSha256: expectedSha256, verified: true,
    });
  }
  async modelImportSigned(
    registry: number, trustStore: number, signedManifestJson: string, snapshotJson: string | null,
    sourcePath: string, archiveTar: boolean, nowUnix: number,
  ): Promise<string> {
    this.record("modelImportSigned", [registry, trustStore, signedManifestJson, snapshotJson, sourcePath, archiveTar, nowUnix]);
    return JSON.stringify({
      verdict: {
        verdict: TRUST_VERDICT.trusted, publisherId: "org.edgeflow", keyId: "k1",
        manifestDigest: "aa".repeat(32), metadataDigest: "bb".repeat(32),
        metadataVersion: 1, rollbackEpoch: 1, issuedAt: 1, expiresAt: 2,
        validSignatures: 1, requiredSignatures: 1, reason: "",
      },
      record: RECORD,
    });
  }
  async runtimeProbeCapabilities(): Promise<string> {
    this.record("runtimeProbeCapabilities", []);
    return JSON.stringify(RUNTIME_CAPS);
  }
  async runtimeCapabilitiesFinalize(capsJson: string): Promise<string> {
    this.record("runtimeCapabilitiesFinalize", [capsJson]);
    return JSON.stringify(RUNTIME_CAPS);
  }
  async runtimeCapabilitiesSerialize(capsJson: string): Promise<string> {
    this.record("runtimeCapabilitiesSerialize", [capsJson]);
    return "edgeflow.runtime.capabilities.v1\nsnapshot_key=cc";
  }
  async runtimeCapabilitiesIsStale(snapshotJson: string, currentJson: string | null): Promise<boolean> {
    this.record("runtimeCapabilitiesIsStale", [snapshotJson, currentJson]);
    return false;
  }
  async runtimeResolveModel(
    registry: number, modelId: string, version: number, variant: string,
    expectedManifestDigest: string | null, capsJson: string | null, verdictJson: string | null,
  ): Promise<string> {
    this.record("runtimeResolveModel", [registry, modelId, version, variant, expectedManifestDigest, capsJson, verdictJson]);
    return JSON.stringify(RESOLUTION);
  }
  async runtimePredictorCreate(engineHandle: number, registry: number, resolutionJson: string): Promise<number> {
    this.record("runtimePredictorCreate", [engineHandle, registry, resolutionJson]);
    return 9001;
  }
}

const RUNTIME_CAPS: RuntimeCapabilities = {
  runtimeId: "executorch",
  runtimeVersion: "1.5.0",
  buildId: "test",
  reportVersion: "edgeflow.runtime.capabilities.v1",
  runtimeAbiVersion: 1,
  version: { major: 1, minor: 5, patch: 0 },
  source: "executorch-adapter",
  confidence: 100,
  snapshotKey: "cc".repeat(32),
  supportedFormats: ["pte"],
  supportedPrecisions: ["fp32"],
  supportedDtypes: ["float32"],
  operatorInventoryKnown: false,
  supportedOps: [],
  capabilityState: new Array(32).fill(0),
  configuredBackend: "cpu",
  observedBackend: "unknown",
};

const RESOLUTION: RuntimeResolution = {
  modelId: "org.edgeflow.facemesh",
  version: 1,
  variant: "fp32",
  manifestDigest: "aa".repeat(32),
  artifactSha256: MANIFEST.artifacts[0].sha256,
  artifactBytes: 2470068,
  runtimeId: "executorch",
  runtimeVersion: "1.5.0",
  buildId: "test",
  snapshotKey: "cc".repeat(32),
  state: MODEL_STATE.installed,
  verdict: MODEL_VERDICT.compatible,
  reasons: 0,
  detail: "",
};

const SIGNED: SignedManifest = {
  manifest: MANIFEST,
  publisherId: "org.edgeflow",
  metadataVersion: 1,
  rollbackEpoch: 1,
  issuedAt: 1,
  expiresAt: 2,
  signatures: [{ keyId: "k1", algorithm: "ed25519", signature: "11".repeat(64) }],
};

test("M1 registry: open, register, import, activate, lease, list, cache and close", async () => {
  const native = new FakeModelNative();
  const registry = await openModelRegistry({ storageRoot: "/tmp/ef-models", quotaBytes: 1024 }, native);
  assert.equal(registry.isClosed, false);
  assert.equal(registry.handle, 101);
  const registerArgs = native.calls[0];
  assert.equal(registerArgs.method, "modelRegistryCreate");
  assert.deepEqual(registerArgs.args, ["/tmp/ef-models", 1024]);

  const registered = await registry.register(MANIFEST);
  assert.equal(registered.state, MODEL_STATE.installed);
  const registerCall = native.calls.find((c) => c.method === "modelRegister")!;
  assert.equal((JSON.parse(registerCall.args[1] as string) as ModelManifest).modelId, "org.edgeflow.facemesh");

  const imported = await registry.importFile(MANIFEST, "/tmp/facemesh.pte");
  assert.equal(imported.manifestDigest, "aa".repeat(32));
  const importCall = native.calls.find((c) => c.method === "modelImportFile")!;
  assert.equal(importCall.args[2], null);

  const generation = await registry.activate("org.edgeflow.facemesh", 1, "fp32");
  assert.equal(generation, 7);
  const lease = await registry.acquireLease("org.edgeflow.facemesh", 1, "fp32");
  assert.equal(lease.lease, 55);
  await registry.releaseLease(lease.lease);
  assert.equal(native.calls.some((c) => c.method === "modelLeaseRelease" && c.args[0] === 55), true);

  const listed = await registry.list();
  assert.equal(listed.total, 1);
  const stats = await registry.cacheStats();
  assert.equal(stats.installedRecords, 1);
  const report = await registry.reconcile();
  assert.equal(report.corruptMetadata, 0);

  await registry.close();
  assert.equal(registry.isClosed, true);
  assert.deepEqual(native.destroyedRegistries, [101]);
  await registry.close();
  assert.deepEqual(native.destroyedRegistries, [101]);

  await assert.rejects(
    () => registry.register(MANIFEST),
    (error: unknown) =>
      error instanceof EdgeFlowError && error.status === EdgeFlowStatus.invalidHandle,
  );
});

test("M1 registry maps native status rejections to EdgeFlowError", async () => {
  const raw = new FakeModelNative();
  const native = wrapEdgeFlowModelNative(raw as unknown as Record<string, any>);
  const registry = await openModelRegistry({ storageRoot: "/tmp/ef" }, native);
  raw.rejectWith = { code: 14, message: "integrity: digest mismatch" };
  await assert.rejects(
    () => registry.importFile(MANIFEST, "/tmp/bad.pte"),
    (error: unknown) =>
      error instanceof EdgeFlowError &&
      error.status === 14 &&
      error.statusName === "integrity" &&
      error.message === "integrity: digest mismatch",
  );
  await registry.close();
});

test("M1 compatibility check sends the snapshot JSON and returns the verdict", async () => {
  const native = new FakeModelNative();
  const registry = await openModelRegistry({ storageRoot: "/tmp/ef" }, native);
  const result = await registry.checkCompatible("org.edgeflow.facemesh", 1, "fp32", {
    runtimeId: "executorch",
    runtimeVersion: { major: 1, minor: 5, patch: 0 },
    supportedFormats: ["pte"],
    supportedPrecisions: ["fp32"],
  });
  assert.equal(result.verdict, MODEL_VERDICT.compatible);
  assert.equal(result.reasons, 0);
  const call = native.calls.find((c) => c.method === "modelCheckCompatible")!;
  assert.equal((JSON.parse(call.args[4] as string) as { runtimeId: string }).runtimeId, "executorch");
  await registry.close();
});

test("M2 trust store: roots, state, verify manifest, signed import and close", async () => {
  const native = new FakeModelNative();
  const registry = await openModelRegistry({ storageRoot: "/tmp/ef" }, native);
  const store = await openTrustStore(
    {
      storageRoot: "/tmp/ef/trust",
      keys: [{ publisherId: "org.edgeflow", keyId: "k1", publicKey: "22".repeat(32) }],
      minSignatures: 1,
    },
    native,
  );
  assert.equal(store.isClosed, false);
  const state = await store.getState("org.edgeflow");
  assert.equal(state.publisherId, "org.edgeflow");
  const verdict = await store.verifyManifest(SIGNED, 1_700_000_000);
  assert.equal(verdict.verdict, TRUST_VERDICT.trusted);
  assert.equal(verdict.validSignatures, 1);

  const imported = await registry.importSigned(store, {
    signedManifest: SIGNED,
    sourcePath: "/tmp/facemesh.pte",
    nowUnix: 1_700_000_000,
  });
  assert.equal(imported.verdict.verdict, TRUST_VERDICT.trusted);
  assert.equal(imported.record.state, MODEL_STATE.installed);
  const call = native.calls.find((c) => c.method === "modelImportSigned")!;
  assert.equal(call.args[1], 201); // trust store handle
  assert.equal(call.args[5], false); // not a TAR archive
  assert.equal(call.args[6], 1_700_000_000);

  await store.close();
  await store.close();
  assert.deepEqual(native.destroyedStores, [201]);
  await assert.rejects(
    () => store.verifyManifest(SIGNED, 1),
    (error: unknown) => error instanceof EdgeFlowError && error.status === EdgeFlowStatus.invalidHandle,
  );
  await registry.close();
});

test("M2/M3 module-level helpers round-trip through the native module", async () => {
  const native = new FakeModelNative();
  assert.equal(await modelManifestDigest(MANIFEST, native), "aa".repeat(32));
  assert.equal(await signedManifestPayload(SIGNED, native), "edgeflow.signed.manifest.v1\n");
  assert.equal(await verifyEd25519("22".repeat(32), "AA==", "33".repeat(64), native), true);
  const integrity = await verifyFileIntegrity("/tmp/f.pte", 10, "44".repeat(32), native);
  assert.equal(integrity.verified, true);

  const caps = await probeRuntimeCapabilities(native);
  assert.equal(caps.runtimeId, "executorch");
  assert.equal(caps.snapshotKey, "cc".repeat(32));
  assert.equal((await finalizeRuntimeCapabilities(caps, native)).runtimeId, "executorch");
  const serialized = await serializeRuntimeCapabilities(caps, native);
  assert.match(serialized, /snapshot_key=/);
  assert.equal(await isRuntimeCapabilitiesStale(caps, undefined, native), false);
});

test("M3 resolveModel sends caps + verdict JSON and returns the pinned resolution", async () => {
  const native = new FakeModelNative();
  const registry = await openModelRegistry({ storageRoot: "/tmp/ef" }, native);
  const resolution = await registry.resolveModel({
    modelId: "org.edgeflow.facemesh",
    version: 1,
    variant: "fp32",
    expectedManifestDigest: "aa".repeat(32),
    runtimeCapabilities: RUNTIME_CAPS,
    trustVerdict: {
      verdict: TRUST_VERDICT.trusted,
      publisherId: "org.edgeflow",
      keyId: "k1",
      manifestDigest: "aa".repeat(32),
      metadataDigest: "bb".repeat(32),
      metadataVersion: 1,
      rollbackEpoch: 1,
      issuedAt: 1,
      expiresAt: 2,
      validSignatures: 1,
      requiredSignatures: 1,
      reason: "",
    },
  });
  assert.equal(resolution.modelId, "org.edgeflow.facemesh");
  assert.equal(resolution.verdict, MODEL_VERDICT.compatible);
  const call = native.calls.find((c) => c.method === "runtimeResolveModel")!;
  assert.equal((JSON.parse(call.args[5] as string) as RuntimeCapabilities).snapshotKey, "cc".repeat(32));
  assert.equal((JSON.parse(call.args[6] as string) as { verdict: number }).verdict, TRUST_VERDICT.trusted);
  await registry.close();
});

test("openModelRegistry rejects with notSupported when no native module is available", async () => {
  await assert.rejects(
    async () => {
      // In Node there is no react-native NativeModules.EdgeFlowModel.
      const { loadDefaultEdgeFlowModelModule } = await import("../src/index.js");
      const native = loadDefaultEdgeFlowModelModule();
      assert.equal(native, null);
      await openModelRegistry({ storageRoot: "/tmp/ef" }, null);
    },
    (error: unknown) => error instanceof EdgeFlowError && error.status === EdgeFlowStatus.notSupported,
  );
});

test("EdgeFlowModelRegistry and EdgeFlowTrustStore cannot be constructed with a closed handle after close", async () => {
  const native = new FakeModelNative();
  const registry = await openModelRegistry({ storageRoot: "/tmp/ef" }, native);
  const store = await openTrustStore(
    { storageRoot: "/tmp/ef/trust", keys: [{ publisherId: "p", keyId: "k", publicKey: "22".repeat(32) }] },
    native,
  );
  await registry.close();
  await store.close();
  assert.throws(() => registry.handle, /closed/);
  assert.throws(() => store.handle, /closed/);
  // Direct construction of the wrapper classes remains possible for tests, but close is idempotent.
  const registry2 = new EdgeFlowModelRegistry(native, 777);
  const store2 = new EdgeFlowTrustStore(native, 888);
  await registry2.close();
  await store2.close();
  assert.deepEqual(native.destroyedRegistries, [101, 777]);
  assert.deepEqual(native.destroyedStores, [201, 888]);
});
