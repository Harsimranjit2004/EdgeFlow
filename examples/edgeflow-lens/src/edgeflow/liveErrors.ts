export type LiveErrorCode =
  | "permission_denied"
  | "camera_unavailable"
  | "model_unavailable"
  | "integrity_failure"
  | "incompatible_runtime"
  | "inference_error"
  | "interrupted"
  | "sdk_missing_live_api";

export const LIVE_ERROR_COPY: Record<LiveErrorCode, { title: string; message: string }> = {
  permission_denied: {
    title: "Camera access is off",
    message: "Live AR needs the front camera. Enable camera access for EdgeFlow Lens in Settings, then tap Start camera again. Photo Coach and the Studio still work with photos you choose.",
  },
  camera_unavailable: {
    title: "Camera unavailable",
    message: "The front camera is not available right now. Close other camera apps or try again after the camera is released.",
  },
  model_unavailable: {
    title: "Face Mesh could not start",
    message: "The bundled Face Mesh model could not be prepared for the predictor. Restart the app or reinstall it; your photos and gallery are not affected.",
  },
  integrity_failure: {
    title: "Model integrity failure",
    message: "The model digest or trust check failed. The model will not be loaded; reinstall a verified model through the public trust/model API.",
  },
  incompatible_runtime: {
    title: "Incompatible runtime",
    message: "The installed native runtime does not satisfy this model/contract. No inference was attempted.",
  },
  inference_error: {
    title: "Analysis failed",
    message: "The predictor returned an error. The overlay was cleared and you can try again.",
  },
  interrupted: {
    title: "Camera interrupted",
    message: "Camera capture was interrupted (backgrounded, call, or system pressure). Preview stopped; restart live preview when ready.",
  },
  sdk_missing_live_api: {
    title: "Live camera needs the full app build",
    message: "This build does not include the EdgeFlow native module. Live AR and photo analysis require the full iOS development build of EdgeFlow Lens; no camera permission was requested and no result was simulated.",
  },
};

export function errorFor(code: LiveErrorCode): { title: string; message: string } {
  return LIVE_ERROR_COPY[code];
}
