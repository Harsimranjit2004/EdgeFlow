// On-device M1 + M2 + M3 verification of the bundled Face Mesh model via the public SDK.
//
// Uses only exported @harsimranjit/edgeflow-sdk APIs (EdgeFlowModel native module):
//   M2: pinned development trust root, Ed25519 signed-manifest verification (durable
//       freshness state), streaming integrity verification of the artifact.
//   M1: model registry, reconcile, signed import (verify -> integrity -> install),
//       activate, lease acquire/release, cache stats, compatibility check.
//   M3: runtime capability probe, pinned resolution against the trust verdict.
//
// The signing key is a *development* demo key shipped with the app (assets/trust).
import {
  EdgeFlowError,
  MODEL_STATE,
  MODEL_VERDICT,
  TRUST_VERDICT,
  openModelRegistry,
  openTrustStore,
  probeRuntimeCapabilities,
  verifyFileIntegrity,
} from "@harsimranjit/edgeflow-sdk";
import { edgeflow } from "./sdk";
import type {
  CapabilitySnapshot,
  CompatibilityResult,
  ModelManifest,
  ModelRecord,
  RuntimeCapabilities,
  RuntimeResolution,
  SignedManifest,
  TrustKey,
  TrustVerdictReport,
} from "@harsimranjit/edgeflow-sdk";

// eslint-disable-next-line @typescript-eslint/no-var-requires
const SIGNED_MANIFEST = require("../../assets/trust/facemesh.signed.json") as SignedManifest;
// eslint-disable-next-line @typescript-eslint/no-var-requires
const ROOT_KEYS = require("../../assets/trust/facemesh.root.json") as TrustKey[];

export interface VerificationStep {
  id: string;
  label: string;
  ok: boolean;
  detail: string;
}

export interface ModelVerification {
  ok: boolean;
  steps: VerificationStep[];
  manifestDigest: string;
  record: ModelRecord | null;
  generation: number | null;
  capabilities: RuntimeCapabilities | null;
  verdict: TrustVerdictReport | null;
  compatibility: CompatibilityResult | null;
  resolution: RuntimeResolution | null;
  trustReusedFromM1Fallback: boolean;
}

const verdictName = (verdict: number): string => {
  const names: Record<number, string> = {
    [TRUST_VERDICT.trusted]: "trusted",
    [TRUST_VERDICT.untrusted]: "untrusted",
    [TRUST_VERDICT.malformed]: "malformed",
    [TRUST_VERDICT.unknownKey]: "unknown key",
    [TRUST_VERDICT.revoked]: "revoked",
    [TRUST_VERDICT.expired]: "expired",
    [TRUST_VERDICT.notYetValid]: "not yet valid",
    [TRUST_VERDICT.thresholdFailed]: "threshold failed",
    [TRUST_VERDICT.replay]: "replay",
    [TRUST_VERDICT.conflict]: "conflict",
    [TRUST_VERDICT.rollbackRejected]: "rollback rejected",
    [TRUST_VERDICT.clockRollback]: "clock rollback",
    [TRUST_VERDICT.unsupportedAlgorithm]: "unsupported algorithm",
    [TRUST_VERDICT.policyRejected]: "policy rejected",
  };
  return names[verdict] ?? `verdict ${verdict}`;
};

const compatVerdictName = (verdict: number): string => {
  if (verdict === MODEL_VERDICT.compatible) return "compatible";
  if (verdict === MODEL_VERDICT.incompatible) return "incompatible";
  if (verdict === MODEL_VERDICT.probeNeeded) return "probe needed";
  return `verdict ${verdict}`;
};

const modelStateName = (state: number): string => {
  const names: Record<number, string> = {
    [MODEL_STATE.registered]: "registered",
    [MODEL_STATE.downloading]: "downloading",
    [MODEL_STATE.validating]: "validating",
    [MODEL_STATE.installing]: "installing",
    [MODEL_STATE.installed]: "installed",
    [MODEL_STATE.failed]: "failed",
    [MODEL_STATE.quarantined]: "quarantined",
    [MODEL_STATE.remoteOnly]: "remote-only",
  };
  return names[state] ?? `state ${state}`;
};

const manifest: ModelManifest = SIGNED_MANIFEST.manifest;

function snapshotFromCapabilities(caps: RuntimeCapabilities): CapabilitySnapshot {
  return {
    runtimeId: caps.runtimeId,
    runtimeVersion: caps.version,
    source: caps.source,
    confidence: caps.confidence,
    supportedFormats: caps.supportedFormats,
    supportedPrecisions: caps.supportedPrecisions,
    supportedOps: caps.supportedOps,
    capabilityState: caps.capabilityState,
    hasExpectedIo: true,
    expectedInput: manifest.input,
    expectedOutput: manifest.output,
  };
}

/**
 * Runs the full EdgeFlow M1/M2/M3 chain for the bundled Face Mesh model.
 * `modelsDir` must be the engine storage root (Documents/models/) where the SDK stages
 * facemesh.pte. Registry and trust state live in subdirectories of that root.
 */
export async function verifyBundledFaceMesh(modelsDir: string, nowUnix: number): Promise<ModelVerification> {
  const steps: VerificationStep[] = [];
  const artifact = manifest.artifacts[0];
  const artifactPath = `${modelsDir}${artifact.path}`;
  let capabilities: RuntimeCapabilities | null = null;
  let verdict: TrustVerdictReport | null = null;
  let record: ModelRecord | null = null;
  let generation: number | null = null;
  let compatibility: CompatibilityResult | null = null;
  let resolution: RuntimeResolution | null = null;
  let trustReusedFromM1Fallback = false;

  // M3 — probe the production runtime adapter (provenance + snapshot_key).
  try {
    capabilities = await probeRuntimeCapabilities();
    const version = `${capabilities.version.major}.${capabilities.version.minor}.${capabilities.version.patch}`;
    steps.push({
      id: "runtime_probe",
      label: "Runtime capabilities (M3 probe)",
      ok: true,
      detail: `${capabilities.runtimeId} ${version} · snapshot ${capabilities.snapshotKey.slice(0, 16)}… · ops inventory ${
        capabilities.operatorInventoryKnown ? "known" : "unknown (probe-needed)"
      } · backend ${capabilities.configuredBackend} (observed ${capabilities.observedBackend})`,
    });
  } catch (error) {
    steps.push({
      id: "runtime_probe",
      label: "Runtime capabilities (M3 probe)",
      ok: false,
      detail: error instanceof EdgeFlowError ? `${error.statusName}: ${error.message}` : String(error),
    });
  }

  // Make sure the bundled model is staged into Documents/models/ (the SDK copies the
  // bundled facemesh.pte on engine create; required on a fresh install).
  try {
    const engine = await edgeflow.createEngine({ maxSessions: 1, storageRoot: "models" });
    await engine.close();
  } catch (error) {
    steps.push({
      id: "stage",
      label: "Stage bundled model (M0 engine)",
      ok: false,
      detail: error instanceof EdgeFlowError ? `${error.statusName}: ${error.message}` : String(error),
    });
  }

  // M2 — pinned root + signed manifest verification.
  let trustStore: Awaited<ReturnType<typeof openTrustStore>> | null = null;
  try {
    trustStore = await openTrustStore({
      storageRoot: `${modelsDir}trust`,
      keys: ROOT_KEYS,
      minSignatures: 1,
    });
    verdict = await trustStore.verifyManifest(SIGNED_MANIFEST, nowUnix);
    const trusted = verdict.verdict === TRUST_VERDICT.trusted;
    steps.push({
      id: "trust_verify",
      label: "Signed manifest verification (M2)",
      ok: trusted,
      detail: `${verdictName(verdict.verdict)} · publisher ${verdict.publisherId} · key ${verdict.keyId} · signatures ${verdict.validSignatures}/${
        verdict.requiredSignatures
      }${verdict.reason ? ` · ${verdict.reason}` : ""}`,
    });
  } catch (error) {
    steps.push({
      id: "trust_verify",
      label: "Signed manifest verification (M2)",
      ok: false,
      detail: error instanceof EdgeFlowError ? `${error.statusName}: ${error.message}` : String(error),
    });
  }

  // M2 — streaming integrity of the artifact file.
  try {
    const integrity = await verifyFileIntegrity(artifactPath, artifact.sizeBytes, artifact.sha256);
    steps.push({
      id: "integrity",
      label: "Artifact integrity (M2)",
      ok: integrity.verified,
      detail: integrity.verified
        ? `${integrity.actualSize} bytes · sha256 ${integrity.actualSha256.slice(0, 16)}… matches manifest`
        : `mismatch: ${integrity.actualSize} bytes · ${integrity.actualSha256.slice(0, 16)}…`,
    });
  } catch (error) {
    steps.push({
      id: "integrity",
      label: "Artifact integrity (M2)",
      ok: false,
      detail: error instanceof EdgeFlowError ? `${error.statusName}: ${error.message}` : String(error),
    });
  }

  // M1 — registry, signed import, activate, lease, compatibility, resolution.
  let registry: Awaited<ReturnType<typeof openModelRegistry>> | null = null;
  try {
    registry = await openModelRegistry({ storageRoot: `${modelsDir}registry` });
    const reconcile = await registry.reconcile();
    steps.push({
      id: "registry_reconcile",
      label: "Registry reconcile (M1)",
      ok: true,
      detail: `transient recovered ${reconcile.transientRecovered} · quarantined ${reconcile.quarantinedTotal} · pointers cleared ${reconcile.activePointersCleared} · corrupt metadata ${reconcile.corruptMetadata}`,
    });

    // Prefer the full verified order (M2 verdict -> M3 precheck -> M2 integrity -> M1 install).
    let imported = false;
    if (verdict && verdict.verdict === TRUST_VERDICT.trusted && trustStore) {
      try {
        const result = await registry.importSigned(trustStore, {
          signedManifest: SIGNED_MANIFEST,
          sourcePath: artifactPath,
          nowUnix,
        });
        record = result.record;
        imported = true;
        steps.push({
          id: "import_signed",
          label: "Signed import → install (M2 + M1)",
          ok: record.state === MODEL_STATE.installed,
          detail: `state ${modelStateName(record.state)} · version ${record.version} · digest ${record.manifestDigest.slice(0, 16)}…`,
        });
      } catch (error) {
        const message = error instanceof EdgeFlowError ? `${error.statusName}: ${error.message}` : String(error);
        steps.push({
          id: "import_signed",
          label: "Signed import → install (M2 + M1)",
          ok: false,
          detail: `${message} — falling back to M1 local import (trust state is fail-closed on repeat verification)`,
        });
        trustReusedFromM1Fallback = true;
      }
    }

    if (!imported) {
      try {
        record = await registry.importFile(manifest, artifactPath);
        steps.push({
          id: "import_file",
          label: "Local import (M1)",
          ok: record.state === MODEL_STATE.installed,
          detail: `state ${modelStateName(record.state)} · version ${record.version} · digest ${record.manifestDigest.slice(0, 16)}…`,
        });
      } catch (error) {
        // Already installed with the same digest can surface as a conflict/invalid state;
        // look the record up so activation still works.
        try {
          record = await registry.lookup(manifest.modelId, manifest.version, manifest.variant);
          steps.push({
            id: "import_file",
            label: "Local import (M1)",
            ok: record.state === MODEL_STATE.installed,
            detail: `already registered · state ${modelStateName(record.state)} · digest ${record.manifestDigest.slice(0, 16)}…`,
          });
        } catch {
          throw error;
        }
      }
    }

    generation = await registry.activate(manifest.modelId, manifest.version, manifest.variant, 0);
    steps.push({
      id: "activate",
      label: "Activate (M1)",
      ok: true,
      detail: `active generation ${generation}`,
    });

    try {
      const lease = await registry.acquireLease(manifest.modelId, manifest.version, manifest.variant);
      await registry.releaseLease(lease.lease);
      steps.push({
        id: "lease",
        label: "Version lease (M1)",
        ok: lease.record.version === manifest.version,
        detail: `leased v${lease.record.version} (state ${modelStateName(lease.record.state)}) and released`,
      });
    } catch (error) {
      steps.push({
        id: "lease",
        label: "Version lease (M1)",
        ok: false,
        detail: error instanceof EdgeFlowError ? `${error.statusName}: ${error.message}` : String(error),
      });
    }

    if (capabilities) {
      try {
        compatibility = await registry.checkCompatible(
          manifest.modelId,
          manifest.version,
          manifest.variant,
          snapshotFromCapabilities(capabilities),
        );
        steps.push({
          id: "compatibility",
          label: "Compatibility check (M1)",
          ok: compatibility.verdict === MODEL_VERDICT.compatible,
          detail: `${compatVerdictName(compatibility.verdict)} · reasons ${compatibility.reasons} · source ${compatibility.source}${
            compatibility.detail ? ` · ${compatibility.detail}` : ""
          }`,
        });
      } catch (error) {
        steps.push({
          id: "compatibility",
          label: "Compatibility check (M1)",
          ok: false,
          detail: error instanceof EdgeFlowError ? `${error.statusName}: ${error.message}` : String(error),
        });
      }

      try {
        resolution = await registry.resolveModel({
          modelId: manifest.modelId,
          version: manifest.version,
          variant: manifest.variant,
          expectedManifestDigest: record?.manifestDigest,
          runtimeCapabilities: capabilities,
          trustVerdict: verdict ?? undefined,
        });
        steps.push({
          id: "resolve",
          label: "Pinned resolution (M3)",
          ok: resolution.verdict === MODEL_VERDICT.compatible && resolution.reasons === 0,
          detail: `${compatVerdictName(resolution.verdict)} · reasons 0x${resolution.reasons.toString(16)} · runtime ${resolution.runtimeId} ${
            resolution.runtimeVersion
          } · snapshot ${resolution.snapshotKey.slice(0, 12)}…${resolution.detail ? ` · ${resolution.detail}` : ""}`,
        });
      } catch (error) {
        steps.push({
          id: "resolve",
          label: "Pinned resolution (M3)",
          ok: false,
          detail: error instanceof EdgeFlowError ? `${error.statusName}: ${error.message}` : String(error),
        });
      }
    }

    try {
      const stats = await registry.cacheStats();
      steps.push({
        id: "cache",
        label: "Storage accounting (M1)",
        ok: true,
        detail: `${stats.installedRecords} installed · ${stats.uniqueBytes} unique bytes · ${stats.orphanBlobs} orphan blobs`,
      });
    } catch (error) {
      steps.push({
        id: "cache",
        label: "Storage accounting (M1)",
        ok: false,
        detail: error instanceof EdgeFlowError ? `${error.statusName}: ${error.message}` : String(error),
      });
    }
  } catch (error) {
    steps.push({
      id: "registry",
      label: "Registry operations (M1)",
      ok: false,
      detail: error instanceof EdgeFlowError ? `${error.statusName}: ${error.message}` : String(error),
    });
  } finally {
    if (registry) await registry.close().catch(() => undefined);
    if (trustStore) await trustStore.close().catch(() => undefined);
  }

  const ok = steps.every((step) => step.ok);
  return {
    ok,
    steps,
    manifestDigest: record?.manifestDigest ?? "",
    record,
    generation,
    capabilities,
    verdict,
    compatibility,
    resolution,
    trustReusedFromM1Fallback,
  };
}
