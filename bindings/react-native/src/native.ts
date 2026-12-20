// W7-A04 — native module lookup.
//
// The facade never imports a platform-specific binding: apps (or tests) inject a
// NativeEdgeFlowModule, or the default lookup resolves the TurboModule /
// legacy NativeModule named "EdgeFlow" from react-native. When react-native is
// not present, or the module is missing (for example in Expo Go, which cannot
// load arbitrary custom native modules), the facade reports an actionable
// loadError and rejects calls with NOT_SUPPORTED before touching native code.
import type { NativeEdgeFlowModule } from "./types";

interface ReactNativeShim {
  TurboModuleRegistry?: { get?: (name: string) => unknown };
  NativeModules?: Record<string, unknown>;
}

export function loadDefaultNativeModule(): NativeEdgeFlowModule | null {
  if (typeof require !== "function") return null;
  try {
    const rn = require("react-native") as ReactNativeShim;
    const turbo = rn?.TurboModuleRegistry?.get?.("EdgeFlow");
    const legacy = rn?.NativeModules?.EdgeFlow;
    const candidate = turbo ?? legacy ?? null;
    if (candidate !== null && typeof candidate === "object") {
      return candidate as NativeEdgeFlowModule;
    }
    return null;
  } catch {
    return null;
  }
}
