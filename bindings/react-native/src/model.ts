// M1 model lifecycle, M2 trust & integrity and M3 runtime resolution / capabilities
// over the frozen C ABI (additive v1; ABI version unchanged).
//
// The native module (EdgeFlowModel) speaks JSON text for value structs and opaque
// numeric tokens for handles. Every call is async (native worker queue); handles are
// closeable owners and repeated closes are local no-ops.
import { EdgeFlowError, EdgeFlowStatus, isEdgeFlowError, statusNameFor } from "./types";

// ---------------------------------------------------------------------------
// Value types (camelCase mirror of ef_model.h / ef_trust.h / ef_runtime.h)
// ---------------------------------------------------------------------------

export const MODEL_STATE = {
  registered: 1,
  downloading: 2,
  validating: 3,
  installing: 4,
  installed: 5,
  failed: 6,
  quarantined: 7,
  remoteOnly: 8,
} as const;

export const MODEL_VERDICT = {
  incompatible: 1,
  compatible: 2,
  probeNeeded: 3,
} as const;

export const TRUST_VERDICT = {
  trusted: 1,
  untrusted: 2,
  malformed: 3,
  unknownKey: 4,
  revoked: 5,
  expired: 6,
  notYetValid: 7,
  thresholdFailed: 8,
  replay: 9,
  conflict: 10,
  rollbackRejected: 11,
  clockRollback: 12,
  unsupportedAlgorithm: 13,
  policyRejected: 14,
} as const;

export interface TensorContract {
  readonly dtype: string;
  readonly rank: number;
  readonly dims: number[];
}

export interface ModelArtifactSpec {
  readonly path: string;
  readonly sizeBytes: number;
  readonly sha256: string;
}

export interface ModelConstraints {
  readonly format: string;
  readonly minAbiVersion: number;
  readonly runtime: { readonly major: number; readonly minor: number; readonly patch: number };
  readonly runtimeId: string;
  readonly requiredPrecision: string;
  readonly requiredBackend: string;
  readonly requiredOps?: string[];
  readonly requiredCapabilities?: number;
}

export interface ModelManifest {
  readonly schemaVersion?: number;
  readonly modelId: string;
  readonly version: number;
  readonly variant: string;
  readonly precision: string;
  readonly backend?: string;
  readonly quality?: string;
  readonly license: string;
  readonly sbomRef?: string;
  readonly artifacts: ModelArtifactSpec[];
  readonly input: TensorContract;
  readonly output: TensorContract;
  readonly constraints: ModelConstraints;
}

export interface ModelRecord {
  readonly modelId: string;
  readonly version: number;
  readonly variant: string;
  readonly manifestDigest: string;
  readonly artifactSha256: string;
  readonly artifactBytes: number;
  readonly artifactCount: number;
  readonly state: number;
  readonly active: boolean;
  readonly activeGeneration: number;
  readonly precision: string;
  readonly backend: string;
  readonly quality: string;
}

export interface ModelCacheStats {
  readonly quotaBytes: number;
  readonly uniqueBytes: number;
  readonly evictableBytes: number;
  readonly orphanBlobBytes: number;
  readonly totalRecords: number;
  readonly installedRecords: number;
  readonly pinnedRecords: number;
  readonly evictableRecords: number;
  readonly orphanBlobs: number;
}

export interface ReconcileReport {
  readonly transientRecovered: number;
  readonly integrityQuarantined: number;
  readonly quarantinedTotal: number;
  readonly activePointersCleared: number;
  readonly orphanStagingRemoved: number;
  readonly orphanBlobsFound: number;
  readonly corruptMetadata: number;
}

export interface CompatibilityResult {
  readonly modelId: string;
  readonly version: number;
  readonly variant: string;
  readonly manifestDigest: string;
  readonly state: number;
  readonly verdict: number;
  readonly reasons: number;
  readonly detail: string;
  readonly source: string;
  readonly confidence: number;
  readonly precision: string;
  readonly backend: string;
  readonly quality: string;
}

export interface CapabilitySnapshot {
  readonly runtimeId: string;
  readonly runtimeAbiVersion?: number;
  readonly runtimeVersion?: { major: number; minor: number; patch: number };
  readonly source?: string;
  readonly confidence?: number;
  readonly supportedFormats?: string[];
  readonly supportedPrecisions?: string[];
  readonly supportedOps?: string[];
  readonly capabilityState?: number[];
  readonly hasExpectedIo?: boolean;
  readonly expectedInput?: TensorContract;
  readonly expectedOutput?: TensorContract;
}

export interface TrustKey {
  readonly publisherId: string;
  readonly keyId: string;
  readonly algorithm?: string;
  readonly publicKey: string; // 64 hex chars (32-byte Ed25519 public key)
  readonly keyState?: "active" | "revoked";
}

export interface SignedManifestSignature {
  readonly keyId: string;
  readonly algorithm?: string;
  readonly signature: string; // 128 hex chars (64-byte Ed25519 signature)
  readonly encoding?: "hex" | "base64";
}

export interface SignedManifest {
  readonly manifest: ModelManifest;
  readonly publisherId: string;
  readonly metadataVersion: number;
  readonly rollbackEpoch: number;
  readonly issuedAt: number;
  readonly expiresAt: number;
  readonly signatures: SignedManifestSignature[];
}

export interface TrustVerdictReport {
  readonly verdict: number;
  readonly publisherId: string;
  readonly keyId: string;
  readonly manifestDigest: string;
  readonly metadataDigest: string;
  readonly metadataVersion: number;
  readonly rollbackEpoch: number;
  readonly issuedAt: number;
  readonly expiresAt: number;
  readonly validSignatures: number;
  readonly requiredSignatures: number;
  readonly reason: string;
}

export interface TrustState {
  readonly publisherId: string;
  readonly metadataVersion: number;
  readonly rollbackEpoch: number;
  readonly lastObservedTime: number;
  readonly metadataDigest: string;
}

export interface IntegrityResult {
  readonly expectedSize: number;
  readonly actualSize: number;
  readonly expectedSha256: string;
  readonly actualSha256: string;
  readonly verified: boolean;
}

export interface RuntimeCapabilities {
  readonly runtimeId: string;
  readonly runtimeVersion: string;
  readonly buildId: string;
  readonly reportVersion: string;
  readonly runtimeAbiVersion: number;
  readonly version: { readonly major: number; readonly minor: number; readonly patch: number };
  readonly source: string;
  readonly confidence: number;
  readonly snapshotKey: string;
  readonly supportedFormats: string[];
  readonly supportedPrecisions: string[];
  readonly supportedDtypes: string[];
  readonly operatorInventoryKnown: boolean;
  readonly supportedOps: string[];
  readonly capabilityState: number[];
  readonly configuredBackend: string;
  readonly observedBackend: string;
}

export interface RuntimeResolution {
  readonly modelId: string;
  readonly version: number;
  readonly variant: string;
  readonly manifestDigest: string;
  readonly artifactSha256: string;
  readonly artifactBytes: number;
  readonly runtimeId: string;
  readonly runtimeVersion: string;
  readonly buildId: string;
  readonly snapshotKey: string;
  readonly state: number;
  readonly verdict: number;
  readonly reasons: number;
  readonly detail: string;
}

export interface SignedImportResult {
  readonly verdict: TrustVerdictReport;
  readonly record: ModelRecord;
}

// ---------------------------------------------------------------------------
// Native module surface (legacy bridge, JSON strings + numeric tokens)
// ---------------------------------------------------------------------------

export interface NativeEdgeFlowModelModule {
  modelManifestDigest(manifestJson: string): Promise<string>;
  modelRegistryCreate(storageRoot: string, quotaBytes: number): Promise<number>;
  modelRegistryDestroy(handle: number): Promise<void>;
  modelRegister(handle: number, manifestJson: string): Promise<string>;
  modelCatalogDiscover(handle: number, manifestJson: string, sourceRef: string): Promise<string>;
  modelLookup(handle: number, modelId: string, version: number, variant: string): Promise<string>;
  modelList(handle: number, includeRemoteOnly: boolean): Promise<string>;
  modelImportFile(handle: number, manifestJson: string, snapshotJson: string | null, sourcePath: string): Promise<string>;
  modelActivate(handle: number, modelId: string, version: number, variant: string, expectedGeneration: number): Promise<number>;
  modelAcquireLease(handle: number, modelId: string, version: number, variant: string): Promise<string>;
  modelLeaseRelease(lease: number): Promise<void>;
  modelRollback(handle: number, modelId: string, targetVersion: number, variant: string, expectedGeneration: number): Promise<number>;
  modelRemove(handle: number, modelId: string, version: number, variant: string, allowDeactivate: boolean): Promise<void>;
  modelCacheStats(handle: number): Promise<string>;
  modelCacheSetQuota(handle: number, quotaBytes: number): Promise<void>;
  modelCacheEvict(handle: number, targetMaxBytes: number): Promise<number>;
  modelRegistryReconcile(handle: number): Promise<string>;
  modelCheckCompatible(handle: number, modelId: string, version: number, variant: string, snapshotJson: string): Promise<string>;
  modelDiscoverCompatible(handle: number, snapshotJson: string): Promise<string>;
  trustSignedPayload(signedManifestJson: string): Promise<string>;
  trustVerifyEd25519(publicKeyHex: string, messageBase64: string, signatureHex: string): Promise<boolean>;
  trustStoreCreate(storageRoot: string, keysJson: string, minSignatures: number, maxClockSkewSeconds: number): Promise<number>;
  trustStoreDestroy(store: number): Promise<void>;
  trustStoreUpdateRoots(store: number, keysJson: string, minSignatures: number): Promise<void>;
  trustStoreResetState(store: number, approved: boolean): Promise<string>;
  trustStoreGetState(store: number, publisherId: string): Promise<string>;
  trustVerifyManifest(store: number, signedManifestJson: string, nowUnix: number): Promise<string>;
  integrityVerifyFile(path: string, expectedSize: number, expectedSha256: string): Promise<string>;
  modelImportSigned(
    registry: number,
    trustStore: number,
    signedManifestJson: string,
    snapshotJson: string | null,
    sourcePath: string,
    archiveTar: boolean,
    nowUnix: number,
  ): Promise<string>;
  runtimeProbeCapabilities(): Promise<string>;
  runtimeCapabilitiesFinalize(capsJson: string): Promise<string>;
  runtimeCapabilitiesSerialize(capsJson: string): Promise<string>;
  runtimeCapabilitiesIsStale(snapshotJson: string, currentJson: string | null): Promise<boolean>;
  runtimeResolveModel(
    registry: number,
    modelId: string,
    version: number,
    variant: string,
    expectedManifestDigest: string | null,
    capsJson: string | null,
    verdictJson: string | null,
  ): Promise<string>;
  runtimePredictorCreate(engineHandle: number, registry: number, resolutionJson: string): Promise<number>;
}

interface ReactNativeShim {
  NativeModules?: Record<string, unknown>;
}

function mapNativeError(caught: unknown): EdgeFlowError {
  if (isEdgeFlowError(caught)) return caught;
  const payload = caught as { code?: unknown; message?: unknown } | undefined;
  const status = Number(payload?.code);
  const code = Number.isFinite(status) ? status : EdgeFlowStatus.internalError;
  const name = statusNameFor(code);
  const message =
    typeof payload?.message === "string" && payload.message.length > 0 ? payload.message : name;
  return new EdgeFlowError(code, name, message);
}

function nativeCall<T>(fn: () => Promise<T>): Promise<T> {
  try {
    return Promise.resolve(fn()).catch((error) => {
      throw mapNativeError(error);
    });
  } catch (error) {
    return Promise.reject(mapNativeError(error));
  }
}

export function wrapEdgeFlowModelNative(raw: Record<string, any>): NativeEdgeFlowModelModule {
  return {
    modelManifestDigest: (m) => nativeCall(() => raw.modelManifestDigest(m)),
    modelRegistryCreate: (root, quota) => nativeCall(() => raw.modelRegistryCreate(root, quota)),
    modelRegistryDestroy: (h) => nativeCall(() => raw.modelRegistryDestroy(h)),
    modelRegister: (h, m) => nativeCall(() => raw.modelRegister(h, m)),
    modelCatalogDiscover: (h, m, s) => nativeCall(() => raw.modelCatalogDiscover(h, m, s)),
    modelLookup: (h, id, v, variant) => nativeCall(() => raw.modelLookup(h, id, v, variant)),
    modelList: (h, remote) => nativeCall(() => raw.modelList(h, remote)),
    modelImportFile: (h, m, s, p) => nativeCall(() => raw.modelImportFile(h, m, s, p)),
    modelActivate: (h, id, v, variant, gen) => nativeCall(() => raw.modelActivate(h, id, v, variant, gen)),
    modelAcquireLease: (h, id, v, variant) => nativeCall(() => raw.modelAcquireLease(h, id, v, variant)),
    modelLeaseRelease: (h) => nativeCall(() => raw.modelLeaseRelease(h)),
    modelRollback: (h, id, v, variant, gen) => nativeCall(() => raw.modelRollback(h, id, v, variant, gen)),
    modelRemove: (h, id, v, variant, allow) => nativeCall(() => raw.modelRemove(h, id, v, variant, allow)),
    modelCacheStats: (h) => nativeCall(() => raw.modelCacheStats(h)),
    modelCacheSetQuota: (h, q) => nativeCall(() => raw.modelCacheSetQuota(h, q)),
    modelCacheEvict: (h, t) => nativeCall(() => raw.modelCacheEvict(h, t)),
    modelRegistryReconcile: (h) => nativeCall(() => raw.modelRegistryReconcile(h)),
    modelCheckCompatible: (h, id, v, variant, s) => nativeCall(() => raw.modelCheckCompatible(h, id, v, variant, s)),
    modelDiscoverCompatible: (h, s) => nativeCall(() => raw.modelDiscoverCompatible(h, s)),
    trustSignedPayload: (s) => nativeCall(() => raw.trustSignedPayload(s)),
    trustVerifyEd25519: (k, m, s) => nativeCall(() => raw.trustVerifyEd25519(k, m, s)),
    trustStoreCreate: (root, keys, min, skew) => nativeCall(() => raw.trustStoreCreate(root, keys, min, skew)),
    trustStoreDestroy: (h) => nativeCall(() => raw.trustStoreDestroy(h)),
    trustStoreUpdateRoots: (h, keys, min) => nativeCall(() => raw.trustStoreUpdateRoots(h, keys, min)),
    trustStoreResetState: (h, approved) => nativeCall(() => raw.trustStoreResetState(h, approved)),
    trustStoreGetState: (h, publisher) => nativeCall(() => raw.trustStoreGetState(h, publisher)),
    trustVerifyManifest: (h, signed, now) => nativeCall(() => raw.trustVerifyManifest(h, signed, now)),
    integrityVerifyFile: (p, size, sha) => nativeCall(() => raw.integrityVerifyFile(p, size, sha)),
    modelImportSigned: (reg, store, signed, snap, path, tar, now) =>
      nativeCall(() => raw.modelImportSigned(reg, store, signed, snap, path, tar, now)),
    runtimeProbeCapabilities: () => nativeCall(() => raw.runtimeProbeCapabilities()),
    runtimeCapabilitiesFinalize: (caps) => nativeCall(() => raw.runtimeCapabilitiesFinalize(caps)),
    runtimeCapabilitiesSerialize: (caps) => nativeCall(() => raw.runtimeCapabilitiesSerialize(caps)),
    runtimeCapabilitiesIsStale: (snap, cur) => nativeCall(() => raw.runtimeCapabilitiesIsStale(snap, cur)),
    runtimeResolveModel: (reg, id, v, variant, digest, caps, verdict) =>
      nativeCall(() => raw.runtimeResolveModel(reg, id, v, variant, digest, caps, verdict)),
    runtimePredictorCreate: (engine, reg, res) => nativeCall(() => raw.runtimePredictorCreate(engine, reg, res)),
  };
}

export function loadDefaultEdgeFlowModelModule(): NativeEdgeFlowModelModule | null {
  if (typeof require !== "function") return null;
  try {
    const rn = require("react-native") as ReactNativeShim;
    const legacy = rn?.NativeModules?.EdgeFlowModel;
    if (legacy !== null && typeof legacy === "object") {
      return wrapEdgeFlowModelNative(legacy as Record<string, any>);
    }
    return null;
  } catch {
    return null;
  }
}

const MISSING_MODEL_MODULE =
  "EdgeFlow model/trust/runtime native module (EdgeFlowModel) is not available. " +
  "Install a development build of @harsimranjit/edgeflow-sdk that includes the " +
  "EdgeFlowModel module (SDK >= 2.3.0).";

let defaultModelNative: NativeEdgeFlowModelModule | null | undefined;

/** Returns the default EdgeFlowModel native module (cached) or null when unavailable. */
export function getModelNativeModule(): NativeEdgeFlowModelModule | null {
  if (defaultModelNative === undefined) defaultModelNative = loadDefaultEdgeFlowModelModule();
  return defaultModelNative;
}

function requireNative(explicit?: NativeEdgeFlowModelModule | null): NativeEdgeFlowModelModule {
  const native = explicit === undefined ? getModelNativeModule() : explicit;
  if (native === null) {
    throw new EdgeFlowError(EdgeFlowStatus.notSupported, statusNameFor(EdgeFlowStatus.notSupported), MISSING_MODEL_MODULE);
  }
  return native;
}

function closed(what: string): EdgeFlowError {
  return new EdgeFlowError(
    EdgeFlowStatus.invalidHandle,
    statusNameFor(EdgeFlowStatus.invalidHandle),
    `${what} is closed`,
  );
}

function parseJson<T>(text: string): T {
  return JSON.parse(text) as T;
}

// ---------------------------------------------------------------------------
// M1 — model registry
// ---------------------------------------------------------------------------

export interface OpenModelRegistryOptions {
  readonly storageRoot: string;
  readonly quotaBytes?: number;
}

export interface LeaseAcquisition {
  readonly lease: number;
  readonly record: ModelRecord;
}

export interface DiscoverCompatibleResult {
  readonly results: CompatibilityResult[];
  readonly total: number;
}

export interface SignedImportOptions {
  readonly signedManifest: SignedManifest;
  readonly snapshot?: CapabilitySnapshot;
  readonly sourcePath: string;
  readonly archiveTar?: boolean;
  readonly nowUnix: number;
}

export interface ResolveModelQuery {
  readonly modelId: string;
  readonly version: number;
  readonly variant: string;
  readonly expectedManifestDigest?: string;
  readonly runtimeCapabilities?: RuntimeCapabilities;
  readonly trustVerdict?: TrustVerdictReport;
}

/** Closeable owner of one M1 model registry handle. */
export class EdgeFlowModelRegistry {
  private handleValue: number | null;
  private readonly native: NativeEdgeFlowModelModule;

  constructor(native: NativeEdgeFlowModelModule, handle: number) {
    this.native = native;
    this.handleValue = handle;
  }

  get isClosed(): boolean {
    return this.handleValue === null;
  }

  /** Opaque token for use with EdgeFlowEngine.createResolvedPredictor / runtimePredictorCreate. */
  get handle(): number {
    if (this.handleValue === null) throw closed("model registry");
    return this.handleValue;
  }

  private current(): number {
    if (this.handleValue === null) throw closed("model registry");
    return this.handleValue;
  }

  async register(manifest: ModelManifest): Promise<ModelRecord> {
    return parseJson<ModelRecord>(await this.native.modelRegister(this.current(), JSON.stringify(manifest)));
  }

  async catalogDiscover(manifest: ModelManifest, sourceRef: string): Promise<ModelRecord> {
    return parseJson<ModelRecord>(
      await this.native.modelCatalogDiscover(this.current(), JSON.stringify(manifest), sourceRef),
    );
  }

  async lookup(modelId: string, version: number, variant: string): Promise<ModelRecord> {
    return parseJson<ModelRecord>(await this.native.modelLookup(this.current(), modelId, version, variant));
  }

  async list(includeRemoteOnly = false): Promise<{ records: ModelRecord[]; total: number }> {
    return parseJson<{ records: ModelRecord[]; total: number }>(
      await this.native.modelList(this.current(), includeRemoteOnly),
    );
  }

  async importFile(
    manifest: ModelManifest,
    sourcePath: string,
    snapshot?: CapabilitySnapshot,
  ): Promise<ModelRecord> {
    return parseJson<ModelRecord>(
      await this.native.modelImportFile(
        this.current(),
        JSON.stringify(manifest),
        snapshot ? JSON.stringify(snapshot) : null,
        sourcePath,
      ),
    );
  }

  async importSigned(trustStore: EdgeFlowTrustStore, options: SignedImportOptions): Promise<SignedImportResult> {
    return parseJson<SignedImportResult>(
      await this.native.modelImportSigned(
        this.current(),
        trustStore.handle,
        JSON.stringify(options.signedManifest),
        options.snapshot ? JSON.stringify(options.snapshot) : null,
        options.sourcePath,
        options.archiveTar === true,
        options.nowUnix,
      ),
    );
  }

  async activate(modelId: string, version: number, variant: string, expectedGeneration = 0): Promise<number> {
    return this.native.modelActivate(this.current(), modelId, version, variant, expectedGeneration);
  }

  async acquireLease(modelId: string, version: number, variant: string): Promise<LeaseAcquisition> {
    const result = parseJson<LeaseAcquisition>(
      await this.native.modelAcquireLease(this.current(), modelId, version, variant),
    );
    return result;
  }

  async releaseLease(lease: number): Promise<void> {
    await this.native.modelLeaseRelease(lease);
  }

  async rollback(modelId: string, targetVersion: number, variant: string, expectedGeneration = 0): Promise<number> {
    return this.native.modelRollback(this.current(), modelId, targetVersion, variant, expectedGeneration);
  }

  async remove(modelId: string, version: number, variant: string, allowDeactivate = false): Promise<void> {
    await this.native.modelRemove(this.current(), modelId, version, variant, allowDeactivate);
  }

  async cacheStats(): Promise<ModelCacheStats> {
    return parseJson<ModelCacheStats>(await this.native.modelCacheStats(this.current()));
  }

  async setCacheQuota(quotaBytes: number): Promise<void> {
    await this.native.modelCacheSetQuota(this.current(), quotaBytes);
  }

  async evict(targetMaxBytes: number): Promise<number> {
    return this.native.modelCacheEvict(this.current(), targetMaxBytes);
  }

  async reconcile(): Promise<ReconcileReport> {
    return parseJson<ReconcileReport>(await this.native.modelRegistryReconcile(this.current()));
  }

  async checkCompatible(
    modelId: string,
    version: number,
    variant: string,
    snapshot: CapabilitySnapshot,
  ): Promise<CompatibilityResult> {
    return parseJson<CompatibilityResult>(
      await this.native.modelCheckCompatible(this.current(), modelId, version, variant, JSON.stringify(snapshot)),
    );
  }

  async discoverCompatible(snapshot: CapabilitySnapshot): Promise<DiscoverCompatibleResult> {
    return parseJson<DiscoverCompatibleResult>(
      await this.native.modelDiscoverCompatible(this.current(), JSON.stringify(snapshot)),
    );
  }

  async resolveModel(query: ResolveModelQuery): Promise<RuntimeResolution> {
    return parseJson<RuntimeResolution>(
      await this.native.runtimeResolveModel(
        this.current(),
        query.modelId,
        query.version,
        query.variant,
        query.expectedManifestDigest ?? null,
        query.runtimeCapabilities ? JSON.stringify(query.runtimeCapabilities) : null,
        query.trustVerdict ? JSON.stringify(query.trustVerdict) : null,
      ),
    );
  }

  /** Releases the native registry handle exactly once; repeated closes are local no-ops. */
  async close(): Promise<void> {
    const current = this.handleValue;
    if (current === null) return;
    this.handleValue = null;
    await this.native.modelRegistryDestroy(current);
  }
}

// ---------------------------------------------------------------------------
// M2 — trust store
// ---------------------------------------------------------------------------

export interface OpenTrustStoreOptions {
  readonly storageRoot: string;
  readonly keys: TrustKey[];
  readonly minSignatures?: number;
  readonly maxClockSkewSeconds?: number;
}

/** Closeable owner of one M2 trust store handle (pinned roots + durable freshness state). */
export class EdgeFlowTrustStore {
  private handleValue: number | null;
  private readonly native: NativeEdgeFlowModelModule;

  constructor(native: NativeEdgeFlowModelModule, handle: number) {
    this.native = native;
    this.handleValue = handle;
  }

  get isClosed(): boolean {
    return this.handleValue === null;
  }

  get handle(): number {
    if (this.handleValue === null) throw closed("trust store");
    return this.handleValue;
  }

  private current(): number {
    if (this.handleValue === null) throw closed("trust store");
    return this.handleValue;
  }

  async updateRoots(keys: TrustKey[], minSignatures: number): Promise<void> {
    await this.native.trustStoreUpdateRoots(this.current(), JSON.stringify(keys), minSignatures);
  }

  async resetState(): Promise<{ prevMetadataVersion: number; prevRollbackEpoch: number }> {
    return parseJson<{ prevMetadataVersion: number; prevRollbackEpoch: number }>(
      await this.native.trustStoreResetState(this.current(), true),
    );
  }

  async getState(publisherId: string): Promise<TrustState> {
    return parseJson<TrustState>(await this.native.trustStoreGetState(this.current(), publisherId));
  }

  async verifyManifest(signedManifest: SignedManifest, nowUnix: number): Promise<TrustVerdictReport> {
    return parseJson<TrustVerdictReport>(
      await this.native.trustVerifyManifest(this.current(), JSON.stringify(signedManifest), nowUnix),
    );
  }

  /** Releases the native trust store handle exactly once. */
  async close(): Promise<void> {
    const current = this.handleValue;
    if (current === null) return;
    this.handleValue = null;
    await this.native.trustStoreDestroy(current);
  }
}

// ---------------------------------------------------------------------------
// Top-level M1/M2/M3 functions
// ---------------------------------------------------------------------------

export async function openModelRegistry(
  options: OpenModelRegistryOptions,
  native?: NativeEdgeFlowModelModule | null,
): Promise<EdgeFlowModelRegistry> {
  const module = requireNative(native);
  const handle = await module.modelRegistryCreate(options.storageRoot, options.quotaBytes ?? 0);
  if (handle === 0) {
    throw new EdgeFlowError(EdgeFlowStatus.internalError, statusNameFor(EdgeFlowStatus.internalError), "model registry create returned no handle");
  }
  return new EdgeFlowModelRegistry(module, handle);
}

export async function openTrustStore(
  options: OpenTrustStoreOptions,
  native?: NativeEdgeFlowModelModule | null,
): Promise<EdgeFlowTrustStore> {
  const module = requireNative(native);
  const handle = await module.trustStoreCreate(
    options.storageRoot,
    JSON.stringify(options.keys),
    options.minSignatures ?? 1,
    options.maxClockSkewSeconds ?? 0,
  );
  if (handle === 0) {
    throw new EdgeFlowError(EdgeFlowStatus.internalError, statusNameFor(EdgeFlowStatus.internalError), "trust store create returned no handle");
  }
  return new EdgeFlowTrustStore(module, handle);
}

export async function modelManifestDigest(
  manifest: ModelManifest,
  native?: NativeEdgeFlowModelModule | null,
): Promise<string> {
  return requireNative(native).modelManifestDigest(JSON.stringify(manifest));
}

export async function signedManifestPayload(
  signedManifest: SignedManifest,
  native?: NativeEdgeFlowModelModule | null,
): Promise<string> {
  return requireNative(native).trustSignedPayload(JSON.stringify(signedManifest));
}

export async function verifyEd25519(
  publicKeyHex: string,
  messageBase64: string,
  signatureHex: string,
  native?: NativeEdgeFlowModelModule | null,
): Promise<boolean> {
  return requireNative(native).trustVerifyEd25519(publicKeyHex, messageBase64, signatureHex);
}

export async function verifyFileIntegrity(
  path: string,
  expectedSize: number,
  expectedSha256: string,
  native?: NativeEdgeFlowModelModule | null,
): Promise<IntegrityResult> {
  return parseJson<IntegrityResult>(
    await requireNative(native).integrityVerifyFile(path, expectedSize, expectedSha256),
  );
}

export async function probeRuntimeCapabilities(
  native?: NativeEdgeFlowModelModule | null,
): Promise<RuntimeCapabilities> {
  return parseJson<RuntimeCapabilities>(await requireNative(native).runtimeProbeCapabilities());
}

export async function finalizeRuntimeCapabilities(
  capabilities: RuntimeCapabilities,
  native?: NativeEdgeFlowModelModule | null,
): Promise<RuntimeCapabilities> {
  return parseJson<RuntimeCapabilities>(
    await requireNative(native).runtimeCapabilitiesFinalize(JSON.stringify(capabilities)),
  );
}

export async function serializeRuntimeCapabilities(
  capabilities: RuntimeCapabilities,
  native?: NativeEdgeFlowModelModule | null,
): Promise<string> {
  return requireNative(native).runtimeCapabilitiesSerialize(JSON.stringify(capabilities));
}

export async function isRuntimeCapabilitiesStale(
  snapshot: RuntimeCapabilities,
  current?: RuntimeCapabilities,
  native?: NativeEdgeFlowModelModule | null,
): Promise<boolean> {
  return requireNative(native).runtimeCapabilitiesIsStale(
    JSON.stringify(snapshot),
    current ? JSON.stringify(current) : null,
  );
}
