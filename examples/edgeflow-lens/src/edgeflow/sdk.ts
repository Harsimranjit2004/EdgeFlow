import {
  ABI_VERSION,
  BUNDLED_FACEMESH_MODEL,
  CAPABILITY_REPORT,
  EdgeFlowStatus,
  LIVE_REFERENCE_CAMERA_COMPONENT,
  RunState,
  SDK_VERSION,
  SURFACE_VERSION,
  createEdgeFlow,
  statusNameFor,
} from "@harsimranjit/edgeflow-sdk";
import type { BundledFaceMeshModel, EdgeFlowFacade, LiveMetrics, SdkCapability } from "@harsimranjit/edgeflow-sdk";

export const PACKAGE_NAME = "@harsimranjit/edgeflow-sdk";
export const PACKAGE_VERSION = "2.5.0";
export const REGISTRY_URL = "https://registry.npmjs.org/@harsimranjit/edgeflow-sdk/-/edgeflow-sdk-2.5.0.tgz";
// Updated after the 2.1.0 registry publication.
export const PACKAGE_INTEGRITY = "sha512-w3bigg0T8N2boxbSfHtvf2ae/wDThc/oI5DfffVEeyDRunqxTWPE3NSJuPSINr+sqWEtBh1BRkQ8yd4+yFoqCA==";
export const CAMERA_COMPONENT_NAME = LIVE_REFERENCE_CAMERA_COMPONENT;
export const FACEMESH_MODEL: BundledFaceMeshModel = BUNDLED_FACEMESH_MODEL;

export const edgeflow: EdgeFlowFacade = createEdgeFlow();
export const capabilities: readonly SdkCapability[] = edgeflow.capabilityReport();

export const sdkSnapshot = {
  packageName: PACKAGE_NAME,
  packageVersion: PACKAGE_VERSION,
  sdkVersion: SDK_VERSION,
  surfaceVersion: SURFACE_VERSION,
  abiVersion: ABI_VERSION,
  available: edgeflow.available,
  loadError: edgeflow.loadError,
  sdkInfo: edgeflow.sdkInfo,
  capabilityCount: capabilities.length,
  statusCount: Object.keys(EdgeFlowStatus).length,
  runStates: Object.keys(RunState).length,
  statusName19: statusNameFor(19),
};

export function nativeIdentity(): {
  available: boolean;
  abiVersion: string;
  runtimeVersion: string;
  reason: string;
} {
  if (!edgeflow.available) {
    return {
      available: false,
      abiVersion: "Unavailable",
      runtimeVersion: "Unavailable",
      reason:
        "EdgeFlow native module is not present in this build. Build with the Expo config plugin from @harsimranjit/edgeflow-sdk and a development build.",
    };
  }
  try {
    return {
      available: true,
      abiVersion: `C ABI ${edgeflow.abiVersion}`,
      runtimeVersion: edgeflow.version,
      reason: "",
    };
  } catch (error) {
    return {
      available: false,
      abiVersion: "Unavailable",
      runtimeVersion: "Unavailable",
      reason: error instanceof Error ? error.message : String(error),
    };
  }
}

export async function readLiveMetrics(): Promise<LiveMetrics | null> {
  if (!edgeflow.available) return null;
  try {
    return await edgeflow.liveMetrics();
  } catch {
    return null;
  }
}

export const MODEL_LIFECYCLE_BLOCKER =
  "The installed public package (2.5.0) binds M1–M10 through the EdgeFlowModel and EdgeFlowRuntime native modules: model registry/signed trust/runtime resolution, sessions/leases, scheduler/admission, pipeline DAG, telemetry, contracts/predictors, reliability and bounded stream. The bundled FaceMesh reference model is verified on-device through the M1/M2/M3 card in Models.";

export { CAPABILITY_REPORT, EdgeFlowStatus, RunState };